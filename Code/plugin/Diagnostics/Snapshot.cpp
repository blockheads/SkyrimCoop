#include <AI/AIProcess.h>
#include <Components/TESContainer.h>
#include <Diagnostics/ActorIndex.h>
#include <Diagnostics/EngineReads.h>
#include <Diagnostics/HeadTrackRead.h>
#include <Diagnostics/Snapshot.h>
#include <Effects/ActiveEffect.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <ExtraData/ExtraDataList.h>
#include <Forms/EffectSetting.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESPackage.h>
#include <Forms/TESRace.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/Actor.h>
#include <Functions/References.h>
#include <Magic/ActorMagicCaster.h>
#include <Magic/EffectItem.h>
#include <Misc/MiddleProcess.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TES.h>
#include <adapters/Actors/Reference.h>
#include <format>
#include <set>

namespace Diagnostics
{
namespace
{
using Json = nlohmann::json;

uint32_t Id(const TESForm* apForm)
{
    return apForm ? apForm->formID : 0;
}

Json SharedName(const ActorIndex& aIndex, uint32_t aForm)
{
    if (!aForm)
        return nullptr;
    if (const auto it = aIndex.find(aForm); it != aIndex.end())
        return std::format("session {}", static_cast<uint64_t>(it->second.body.actor));
    return std::format("{:08X}", aForm);
}

Json Identity(Actor& aActor)
{
    const auto* base = Cast<TESNPC>(aActor.baseForm);
    Json info{{"name", aActor.GetDisplayFullName()},
              {"base", Id(aActor.baseForm)},
              {"race", Id(aActor.race)},
              {"mount", aActor.IsMount()},
              {"temporary_base", base && base->IsTemporary()},
              {"template_base", base && base->IsTemporary() ? Id(base->GetTemplateBase()) : 0}};
    if (base)
    {
        info["female"] = (base->actorData.flags & TESActorBaseData::IS_FEMALE) != 0;
        info["weight"] = base->weight;
        info["level"] = base->actorData.level;
    }
    return info;
}

Json Placement(Actor& aActor)
{
    const bool linked = aActor.extraData.Contains(ExtraDataType::Interaction);
    const auto& p = aActor.position;
    const auto& r = aActor.rotation;
    return {{"position", {p.x, p.y, p.z}},
            {"rotation", {r.x, r.y, r.z}},
            {"cell", Id(aActor.parentCell)},
            {"worldspace", Id(aActor.GetWorldSpace())},
            {"has_3d", aActor.GetNiNode() != nullptr},
            {"disabled", aActor.IsDisabled()},
            {"riding", linked && !aActor.IsMount()},
            {"ridden", linked && aActor.IsMount()},
            {"getting_on_off", (aActor.flags2 & Actor::GETTING_ON_OFF_MOUNT) != 0}};
}

Json Condition(Actor& aActor)
{
    const auto* process = aActor.currentProcess;
    const auto* middle = process ? process->middleProcess : nullptr;
    const auto& state = aActor.actorState;
    std::array<uint32_t, 4> casting{};
    for (size_t i = 0; i < casting.size(); ++i)
        if (const auto* caster = aActor.casters[i])
            casting[i] = Id(caster->pCurrentSpell);
    ENGINE_FUNCTION(queued, 40011);
    return {{"dead", aActor.IsDead()},
            {"bleeding_out", state.IsBleedingOut()},
            {"weapon_drawn", state.IsWeaponDrawn()},
            {"weapon_state", state.GetWeaponState()},
            {"sneaking", state.IsSneaking()},
            {"noise", aActor.iActionValue},
            {"sit_sleep", state.GetSitSleepState()},
            {"knock", state.GetKnockState()},
            {"deferred_kill", aActor.IsInDeferredKill()},
            {"kill_queued", process && queued(process)},
            {"alpha", middle ? middle->alphaMult : -1.f},
            {"casting", casting},
            {"hands", {process ? Id(process->equippedObject[0]) : 0, process ? Id(process->equippedObject[1]) : 0}}};
}

void Equipment(const Actor& aActor, Json& aRow)
{
    std::multiset<uint32_t> worn, left;
    const auto* changes = aActor.FindContainerChanges();
    if (changes && changes->entries)
        for (const auto* row : *changes->entries)
        {
            if (!row || !row->form || !row->dataList)
                continue;
            for (const auto* list : *row->dataList)
            {
                if (!list)
                    continue;
                const bool offHand = list->Contains(ExtraDataType::WornLeft);
                if (offHand || list->Contains(ExtraDataType::Worn))
                    worn.insert(row->form->formID);
                if (offHand)
                    left.insert(row->form->formID);
            }
        }
    aRow["equipment"] = worn;
    aRow["worn_left"] = left;
}

Json Effects(Actor& aActor)
{
    auto result = Json::array();
    if (auto* effects = aActor.GetActiveEffects())
        for (const auto* effect : *effects)
        {
            if (!effect)
                continue;
            const auto* item = static_cast<const EffectItem*>(effect->pEffect);
            result.push_back({{"effect", item ? Id(item->pEffectSetting) : 0},
                              {"spell", Id(effect->pSpell)},
                              {"caster", TESObjectREFR::ActorIdByHandle(effect->hCaster)},
                              {"magnitude", effect->fMagnitude},
                              {"elapsed", effect->fElapsedSeconds},
                              {"duration", effect->fDuration},
                              {"flags", effect->uiFlags}});
        }
    return result;
}

void Ai(Actor& aActor, const ActorIndex& aIndex, Json& aRow)
{
    const auto seen = ReadAttention(aActor);
    const auto* process = aActor.currentProcess;
    const auto* running = process ? process->currentPackage.package : nullptr;
    auto slots = Json::array();
    for (const auto form : seen.slots)
        slots.push_back(SharedName(aIndex, form));
    auto targets = Json::array();
    if (seen.shut)
        targets = "unread";
    else
        for (const auto form : HeadTrackRead::Targets(seen.slots, aActor.formID, seen.alternates))
            targets.push_back(SharedName(aIndex, form));
    ENGINE_FUNCTION(talking, 37266);
    ENGINE_FUNCTION(inCombat, 21576);
    double fighting{};
    inCombat(&aActor, nullptr, nullptr, &fighting);
    aRow["ai"] = {{"combat_target", seen.combatTarget},
                  {"killer", TESObjectREFR::ActorIdByHandle(aActor.killerHandle)},
                  {"running_package", Id(running)},
                  {"package_target", seen.packageTarget},
                  {"furniture", seen.furniture},
                  {"follow_target", seen.follow},
                  {"talking", process && talking(&aActor)},
                  {"head_track_slots", std::move(slots)},
                  {"head_track_shut", seen.shut ? Json(seen.shut) : nullptr}};
    aRow["ai_state"] = {{"package", seen.package},           {"scene", seen.scene},
                        {"combat", aActor.GetCombatState()}, {"combat_target", seen.combatTarget},
                        {"in_combat", fighting == 1.0},      {"head_track", std::move(targets)}};
}

Json Details(Actor& aActor, const ActorLink& aLink, const std::vector<Visual>& aVisuals, Json& aRow)
{
    const auto* process = aActor.currentProcess;
    const auto* package = process ? process->currentPackage.package : nullptr;
    const auto* model = aActor.GetNiNode();
    const auto* body = aActor.Get3D1(false);
    const auto handle = aActor.GetHandle().handle.iBits;
    std::set<uint32_t> camera, shown, playing;
    for (const auto& effect : aVisuals)
        if (effect.target == handle && effect.form)
        {
            shown.insert(effect.form);
            if (!effect.finished)
                (effect.camera ? camera : playing).insert(effect.form);
        }
    aRow["visuals"] = playing;
    ENGINE_FUNCTION(fade, 39451);
    ENGINE_FUNCTION(submerged, 37448);
    const auto& state = aActor.actorState;
    Json mod{{"session_id", -1},
             {"life", static_cast<uint32_t>(aLink.body.life)},
             {"process_level", process ? int(process->processLevel) : -1},
             {"package_type", package ? int(package->packType) : -1},
             {"fade_state", process ? fade(aActor.currentProcess) : 0},
             {"selected_spells", {Id(aActor.magicItems[0]), Id(aActor.magicItems[1])}},
             {"process_me", (aActor.flags1 & Actor::kProcessMe) != 0},
             {"body_hidden", body && (body->flags & NiAVObject::kHidden)},
             {"visuals_shown", shown},
             {"camera_visuals", camera},
             {"voice", {{"callback", aActor.soundCallBackSet}, {"seconds", aActor.fVoiceTimer}}},
             {"water",
              {{"swimming", state.IsSwimming()},
               {"head_under", (aActor.flags2 & Actor::kUnderwater) != 0},
               {"seconds_under", aActor.fUnderWaterTimer},
               {"submerged", aActor.parentCell ? submerged(&aActor, aActor.position.z, aActor.parentCell) : 0.f}}},
             {"pose_visibility",
              {{"drawn", model && !(model->flags & NiAVObject::kNotVisible)},
               {"was_in_frustum", (aActor.flags1 & (1u << 21)) != 0},
               {"culling_state", aActor.cullingState & 0xFu},
               {"last_seen", aActor.iLastSeenTime}}},
             {"runtime",
              {{"life_state", ActorState::LifeStateOf(state.flags1)},
               {"state1", state.flags1},
               {"state2", state.flags2},
               {"persistent", aActor.IsPersistent()},
               {"extra_package", aActor.extraData.Contains(ExtraDataType::Package)},
               {"extra_package_data", HasPackageData(aActor)}}}};
    if (aLink.body.actor != Coop::SubjectId{})
        mod["session_id"] = static_cast<uint64_t>(aLink.body.actor);
    if (aActor.IsMount())
    {
        ENGINE_FUNCTION(ride, 38706);
        mod["player_can_ride"] = ride(PlayerCharacter::Get(), &aActor);
    }
    return mod;
}

Json Observe(Actor& aActor, const ActorIndex& aIndex, const std::vector<Visual>& aVisuals)
{
    const auto it = aIndex.find(aActor.formID);
    const auto link = it == aIndex.end() ? ActorLink{} : it->second;
    Json row{{"role", link.copy ? "copy" : "own"},
             {"player", link.player || aActor.formID == 0x14},
             {"identity", Identity(aActor)},
             {"placement", Placement(aActor)},
             {"state", Condition(aActor)},
             {"values",
              {{"health", aActor.GetActorValue(24)},
               {"magicka", aActor.GetActorValue(25)},
               {"stamina", aActor.GetActorValue(26)},
               {"max_health", aActor.GetActorPermanentValue(24)},
               {"max_magicka", aActor.GetActorPermanentValue(25)},
               {"max_stamina", aActor.GetActorPermanentValue(26)}}},
             {"effects", Effects(aActor)}};
    row["mod"] = Details(aActor, link, aVisuals, row);
    Ai(aActor, aIndex, row);
    Equipment(aActor, row);
    if (aActor.GetNiNode())
    {
        row["pose"] = BodyPose(aActor);
        row["ragdoll"] = Ragdoll(aActor);
    }
    return row;
}
} // namespace

nlohmann::json ActorSnapshot(uint32_t aForm, const Coop::CopyView* apView)
{
    auto* actor = Cast<Actor>(TESForm::GetById(aForm));
    if (!actor || actor->IsDeleted() || actor->IsStillLoading() || !PlayerCharacter::Get())
        return nullptr;
    const Coop::Native::Reference ref(actor->GetHandle().handle.iBits, actor, aForm);
    return ref.Get() ? Observe(*actor, IndexActors(apView), Visuals()) : Json(nullptr);
}

nlohmann::json WorldSnapshot(const Coop::CopyView* apView)
{
    Json world = Json::object();
    const auto* lists = ProcessLists::Get();
    auto* player = PlayerCharacter::Get();
    if (!player || !lists || player->IsStillLoading())
        return world;

    // Copy both tiers before looking up handles. A query can change the process lists.
    std::set<uint32_t> handles;
    for (const auto* list : {&lists->highActorHandleArray, &lists->middleHighActorHandleArray})
        if (list->data && list->length)
            handles.insert(list->data, list->data + list->length);
    const auto index = IndexActors(apView);
    const auto visuals = Visuals();
    world["20"] = Observe(*player, index, visuals);
    for (const auto handle : handles)
    {
        const Coop::Native::Reference ref(handle);
        auto* actor = ref.Get();
        if (!actor || actor == player || actor->IsStillLoading() || !actor->GetNiNode())
            continue;
        world[std::to_string(actor->formID)] = Observe(*actor, index, visuals);
    }
    return world;
}
} // namespace Diagnostics
