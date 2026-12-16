#include <AI/AIProcess.h>
#include <AI/Movement/PlayerControls.h>
#include <Camera/PlayerCamera.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Misc.h>
#include <Havok/Ragdoll.h>
#include <Interface/UI.h>
#include <Misc/BSString.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <TES.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Death/PlayerDeath.h>
#include <adapters/Saves/Creation.h>
#include <adapters/World/Loaded.h>
#include <bit>
#include <death/DeathCallbacks.h>
#include <utility>

namespace Coop::Native
{
void PlayerDeath::HoldReload(bool aHold)
{
    if (aHold == m_reloadTime.has_value())
        return;
    // 40748 compares its death clock with fPlayerDeathReloadTime. Preserve even a mod's exact bits.
    POINTER_SKYRIMSE(Setting, reload, 371051);
    if (aHold)
        m_reloadTime = std::exchange(reload->data, std::bit_cast<uint32_t>(1e9f));
    else if (m_reloadTime)
    {
        reload->data = *m_reloadTime;
        m_reloadTime.reset();
    }
}

std::optional<DeathObservation> PlayerDeath::Observe() const
{
    auto* player = PlayerCharacter::Get();
    const auto* ui = UI::Get();
    if (!player || !ui || Creation::Loading() || !InWorld() || !BSInputEnableManager::Get())
        return {};
    DeathObservation seen;
    seen.paused = ui->numPausesGame != 0;
    const auto* camera = PlayerCamera::Get();
    seen.storyCamera = camera && camera->state && camera->state->id == TESCameraState::kAnimated;
    const auto life = ActorState::LifeStateOf(player->actorState.flags1);
    if (life == ActorState::kLifeDying)
        seen.stage = LifeStage::Dying;
    else if (life == ActorState::kLifeDead || player->IsDead())
        seen.stage = LifeStage::Dead;
    return seen;
}

uint32_t PlayerDeath::DeathControls() const
{
    using Map = BSInputEnableManager;
    return Map::kMovement | Map::kFighting | Map::kActivate | Map::kSneaking | Map::kPOVSwitch | Map::kJumping;
}

uint32_t PlayerDeath::MovementControl() const
{
    return BSInputEnableManager::kMovement;
}

uint32_t PlayerDeath::EnabledControls() const
{
    auto* map = BSInputEnableManager::Get();
    return map ? map->enabledControls : 0;
}

void PlayerDeath::Toggle(uint32_t aFlags, bool aEnable)
{
    if (auto* map = BSInputEnableManager::Get())
        m_toggle(map, aFlags, aEnable);
}

std::optional<Destination> PlayerDeath::Position(const ActorKey* apCopy) const
{
    const auto ref = apCopy ? m_copies.Resolve(*apCopy) : Reference{};
    const auto* actor = apCopy ? ref.Get() : PlayerCharacter::Get();
    if (!actor || !actor->parentCell)
        return {};
    const auto* space = actor->GetWorldSpace();
    const auto& at = actor->position;
    return Destination{space ? space->formID : 0, {SubjectId{actor->parentCell->formID}, at.x, at.y, at.z}};
}

bool PlayerDeath::Watch(const ActorKey& aTarget)
{
    const auto ref = m_copies.Resolve(aTarget);
    auto* actor = ref.Get();
    auto* camera = PlayerCamera::Get();
    if (!camera || !actor || actor->IsDead() || !actor->GetNiNode())
        return false;
    camera->Spectate(actor);
    return true;
}

void PlayerDeath::ClearWatch(bool aReplaced)
{
    auto* camera = aReplaced ? nullptr : PlayerCamera::Get();
    if (camera)
        camera->Spectate(nullptr);
    else
        PlayerCamera::ForgetSpectator();
}

void PlayerDeath::KeepOutside()
{
    if (auto* camera = PlayerCamera::Get())
        camera->KeepSpectating();
}

bool PlayerDeath::ShowDeath(const ActorKey& aCopy, bool aLive)
{
    const auto ref = m_copies.Resolve(aCopy);
    auto* actor = ref.Get();
    if (!actor || !actor->GetNiNode())
        return false;
    if (actor->IsDead())
        return true;
    if (aLive)
        return m_kill(aCopy) && actor->IsDead();
    // Late registration starts in the recorded state. Do not replay an old death event.
    ENGINE_FUNCTION(setLife, 37612);
    setLife(actor, ActorState::kLifeDead);
    return actor->IsDead();
}

bool PlayerDeath::Player(const Actor* apActor) const
{
    return apActor && (apActor == PlayerCharacter::Get() || m_copies.PlayerCopy(apActor));
}

ActorLife PlayerDeath::Killer(const Actor* apActor) const
{
    if (m_copies.PlayerCopy(apActor))
        if (const auto key = m_copies.Key(apActor))
            return key->body;
    return {};
}

std::optional<float> PlayerDeath::BodyWeight(const NiAVObject* apRoot) const
{
    auto* ref = apRoot ? apRoot->userData : nullptr;
    auto* actor = ref && ref->formType == Actor::Type ? static_cast<Actor*>(ref) : nullptr;
    if (!actor || actor->GetNiNode() != apRoot || !DeathCallbacks::WeighsRagdoll(Player(actor), actor->IsDead()))
        return {};
    float mass = 0;
    for (const auto* body : RagdollBodiesOf(*actor))
        if (body)
            mass += BodyMass(*body);
    return mass;
}

void PlayerDeath::DisableHeldCollision(Actor& aActor)
{
    for (auto* body : HeldBodiesOf(aActor))
        if (body)
            SetBodyLayer(*body, kNonCollidableLayer);
}

Actor* PlayerDeath::Copy(TESObjectREFR* apTarget) const
{
    auto* actor = apTarget && apTarget->formType == Actor::Type ? static_cast<Actor*>(apTarget) : nullptr;
    return m_copies.PlayerCopy(actor) ? actor : nullptr;
}

bool PlayerDeath::DragText(BSString* apText)
{
    return apText && apText->Set("Hold to drag");
}

void PlayerDeath::OnShow(PlayerCharacter* apPlayer)
{
    ENGINE_FUNCTION(queued, 39033);
    // Both callers have the ash mark. 39033 means the models are still changing.
    if (!apPlayer)
        return;
    const auto dead = queued() ? std::nullopt : std::optional{apPlayer->IsDead()};
    if (DeathCallbacks::HidesMarkedBody(dead))
        if (auto* root = apPlayer->Get3D1(false))
            root->flags |= NiAVObject::kHidden;
}

void PlayerDeath::HideBody(bool aHidden)
{
    auto* player = PlayerCharacter::Get();
    if (aHidden)
        return OnShow(player);
    if (!player)
        return;
    // A returning summoner can keep its process. The ash script can also finish after revival.
    if (player->currentProcess && player->currentProcess->GetAlpha() == 0.f)
    {
        player->currentProcess->SetAlpha(1.f);
        player->UpdateAlpha();
    }
    if (auto* camera = PlayerCamera::Get())
    {
        ENGINE_FUNCTION(show, 40476);
        show(player, camera->IsFirstPerson());
    }
}
} // namespace Coop::Native
