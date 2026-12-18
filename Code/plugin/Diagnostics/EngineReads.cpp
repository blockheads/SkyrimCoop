#include <AI/AIProcess.h>
#include <Camera/PlayerCamera.h>
#include <Diagnostics/EngineReads.h>
#include <Diagnostics/HeadTrackRead.h>
#include <Diagnostics/Snapshot.h>
#include <Effects/ReferenceEffect.h>
#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraPackageData.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESPackage.h>
#include <Forms/TESQuest.h>
#include <Forms/TESRace.h>
#include <Functions/Actor.h>
#include <Havok/Ragdoll.h>
#include <Havok/Raycast.h>
#include <Havok/bhkCharacterController.h>
#include <Misc/MiddleProcess.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <Primitives.h>
#include <RTTI.h>
#include <TES.h>
#include <algorithm>
#include <cmath>

namespace Diagnostics
{
std::vector<Visual> Visuals(bool aPlayingOnly)
{
    std::vector<Visual> result;
    auto* lists = ProcessLists::Get();
    if (!lists)
        return result;
    const BSScopedLock<BSRecursiveLock> lock(lists->magicEffectsLock);
    const auto& effects = lists->magicEffects;
    for (uint32_t i = 0; effects.data && i < effects.length; ++i)
    {
        const auto* effect = Cast<ReferenceEffect>(effects[i]);
        if (!effect || (aPlayingOnly && (effect->bFinished || !effect->hTarget)))
            continue;
        auto& row = result.emplace_back();
        row.target = effect->hTarget;
        row.aim = effect->hAimTarget;
        row.finished = effect->bFinished;
        row.cell = effect->pCell ? effect->pCell->formID : 0;
        row.age = effect->age;
        row.lifetime = effect->lifetime;
        row.camera = !aPlayingOnly && effect->pController && effect->pController->EffectAttachesToCamera();
        if (const auto* shader = Cast<ShaderReferenceEffect>(effects[i]))
        {
            row.shader = true;
            row.form = shader->pEffectShader ? shader->pEffectShader->formID : 0;
        }
        else if (const auto* model = Cast<ModelReferenceEffect>(effects[i]))
        {
            row.form = model->pArtObject ? model->pArtObject->formID : 0;
            row.attached = (model->uiFlags & 1) != 0;
            if (const auto* node = model->pArtObject3D)
            {
                row.loaded = true;
                row.inScene = node->parent != nullptr;
                row.hidden = (node->flags & NiAVObject::kHidden) != 0;
                const auto& p = node->world.translate;
                row.position = {p.x, p.y, p.z};
            }
        }
    }
    return result;
}

bool HasPackageData(const Actor& aActor)
{
    const BSReadLockGuard guard(aActor.extraData.lock);
    const auto* data = static_cast<const ExtraPackageData*>(aActor.extraData.GetByTypeUnlocked(ExtraDataType::PackageData));
    return data && data->data;
}

Attention ReadAttention(Actor& aActor, ActorRead aRead)
{
    Attention read;
    auto* process = aActor.currentProcess;
    const auto* player = PlayerCharacter::Get();
    if (!process || !player)
        return read;
    const auto* package = aRead == ActorRead::Gameplay ? aActor.GetCurrentPackage() : process->currentPackage.package;
    read.package = package ? package->formID : 0;
    if (package && process->currentPackage.package == package)
        read.packageTarget = TESObjectREFR::FormIdByHandle(process->currentPackage.target);
    if (aRead == ActorRead::Gameplay)
    {
        ENGINE_FUNCTION(scene, 37247);
        if (const auto* current = scene(&aActor))
            read.scene = current->formID;
    }
    const auto* middle = process->middleProcess;
    if (middle)
        read.furniture = TESObjectREFR::FormIdByHandle(middle->occupiedFurniture);
    read.follow = TESObjectREFR::FormIdByHandle(process->followTarget);
    read.combatTarget = TESObjectREFR::ActorIdByHandle(aActor.combatHandle);
    const auto* high = process->highProcess;
    if (high)
        for (size_t i = 0; i < read.slots.size(); ++i)
            if (high->headTracked[i])
                read.slots[i] = TESObjectREFR::FormIdByHandle(high->headTrackTarget[i]);

    // The ProcessTracking gate (38009) can ignore populated slots, notably off screen.
    POINTER_SKYRIMSE(Setting, disabled, 381267);
    POINTER_SKYRIMSE(float, normal, 370871);
    POINTER_SKYRIMSE(float, large, 370879);
    const auto* race = aActor.race;
    const auto* distance = race && race->size == TESRace::kSizeExtraLarge ? large.Get() : normal.Get();
    const auto* setting = disabled.Get();
    if (!distance || !setting)
        return read;
    const float range = *distance;
    const auto& p = aActor.position;
    const auto& q = player->position;
    const auto* controller = middle ? middle->charController : nullptr;
    const auto* camera = PlayerCamera::Get();
    read.shut = HeadTrackRead::ShutBy({
        .Life = ActorState::LifeStateOf(aActor.actorState.flags1),
        .Dead = aActor.IsDead(),
        .Disabled = static_cast<uint8_t>(setting->data) != 0,
        .Knock = aActor.actorState.GetKnockState(),
        .SitSleep = aActor.actorState.GetSitSleepState(),
        .ProcessLevel = process->processLevel,
        .HasController = controller != nullptr,
        .LodDistance = controller ? controller->lodDistance : 0.f,
        .Range = range,
        .FarFromPlayer = std::hypot(p.x - q.x, p.y - q.y, p.z - q.z) > range && aActor.GetFaceGenAnimationData(),
        .TrackingOn = (aActor.actorState.flags2 & 8) != 0,
        .RaceTracks = race && (race->raceFlags & TESRace::kUseHeadTrackAnims) != 0,
        .Has3D = aActor.GetNiNode() != nullptr,
        .Player = &aActor == player,
        .ThirdPerson = camera && camera->state && camera->state->id >= TESCameraState::kThirdPerson});
    read.alternates = !(player->flagsB0A & 4) && read.scene && (aActor.flags1 & 0x180) == 0x180 &&
                      aActor.fVoiceTimer <= 0.f && !process->IsTalkingToPlayer();
    return read;
}

nlohmann::json BodyPose(Actor& aActor)
{
    auto* root = aActor.Get3D1(false);
    if (!root || !aActor.parentCell)
        return nullptr;
    static const BSFixedString s_pelvis("NPC Pelvis [Pelv]"), s_head("NPC Head [Head]"), s_root("NPC Root [Root]");
    const auto* pelvis = root->GetByName(s_pelvis);
    const auto* head = root->GetByName(s_head);
    if (!pelvis || !head)
        return nullptr;
    const auto* skeleton = root->GetByName(s_root);
    const auto& p = aActor.position;
    float from[]{p.x, p.y, p.z + 50.f};
    const float to[]{p.x, p.y, p.z - 2000.f};
    auto skipped = nlohmann::json::array();
    for (int i = 0; i < 4; ++i)
    {
        const auto hit = GameRaycast::CastRay(from, to, 30, aActor.formID, aActor.parentCell);
        if (!hit || !hit->Hit)
            return nullptr;
        const float floor = hit->Point[2];
        const bool actor = Cast<Actor>(TESForm::GetById(hit->Reference)) != nullptr;
        if (hit->Layer != 12 && !hit->Simulated && !actor)
            return {{"floor_gap", p.z - floor}, {"root", root->world.translate.z - floor},
                    {"skeleton", (skeleton ? skeleton : root)->world.translate.z - floor},
                    {"pelvis", pelvis->world.translate.z - floor}, {"head", head->world.translate.z - floor},
                    {"floor", hit->Reference}, {"skipped", std::move(skipped)}};
        // Skip trigger volumes, actors and loose items. Keep what was passed: the actor may stand on it.
        skipped.push_back({{"ref", hit->Reference}, {"layer", hit->Layer}, {"simulated", hit->Simulated},
                           {"actor", actor}, {"gap", p.z - floor}});
        from[2] = floor - .5f;
    }
    return nullptr;
}

nlohmann::json Ragdoll(const Actor& aActor)
{
    const auto bodies = RagdollBodiesOf(aActor);
    if (bodies.empty())
        return nullptr;
    unsigned awake{}, inWorld{};
    float fastest{};
    for (const auto* part : bodies)
    {
        const auto* body = part ? part->referencedObject : nullptr;
        auto* world = body ? WorldOf(*body) : nullptr;
        if (!world)
            continue;
        const BSReadLockGuard lock(world->worldLock);
        ++inWorld;
        awake += body->IsActive();
        const auto& v = body->linearVelocity;
        const auto speed = std::hypot(v[0], v[1], v[2]) * cHavokToGame;
        fastest = std::max(fastest, speed);
    }
    return {{"bodies", bodies.size()}, {"in_world", inWorld}, {"awake", awake}, {"fastest", fastest}};
}
} // namespace Diagnostics
