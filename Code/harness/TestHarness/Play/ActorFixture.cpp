#include <AI/AIProcess.h>
#include <Diagnostics/ActorIndex.h>
#include <Diagnostics/EngineReads.h>
#include <Diagnostics/Snapshot.h>
#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraFactionChanges.h>
#include <ExtraData/ExtraLeveledCreature.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <Forms/ActorValueInfo.h>
#include <Forms/MagicItem.h>
#include <Forms/TESFaction.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESPackage.h>
#include <Forms/TESQuest.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/Magic.h>
#include <Functions/References.h>
#include <Misc/MiddleProcess.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <References.h>
#include <TES.h>
#include <TestHarness/Play/ActorFixture.h>
#include <TestHarness/Play/ActorProbes.h>
#include <TestHarness/Play/LocalPlay.h>
#include <Utils.h>
#include <adapters/Actors/Reference.h>
#include <format>
#include <set>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

Json Failure(const char* apReason)
{
    return {{"ok", false}, {"error", apReason}};
}

Json SpellEffect(uint32_t aSpell, uint32_t aEffect)
{
    auto* player = PlayerCharacter::Get();
    auto* spell = Cast<MagicItem>(TESForm::GetById(aSpell));
    if (!player || !spell)
        return Failure("Missing player or spell");
    for (auto* item : spell->listOfEffects)
    {
        const auto* effect = item ? item->pEffectSetting : nullptr;
        if (!effect || effect->formID != aEffect)
            continue;
        ENGINE_FUNCTION(resistance, 38737);
        return {{"ok", true},
                {"magnitude", item->data.fMagnitude},
                {"taper_weight", effect->taperWeight},
                {"taper_duration", effect->taperDuration},
                {"taper_power", effect->taperCurve},
                {"resistance_factor", resistance(&player->magicTarget, spell, item, nullptr)},
                {"difficulty", GameplayFormulas::CalculateRealDamage(player, 1.f, false)}};
    }
    return Failure("Spell has no such effect");
}

Json NameData(uint32_t aForm)
{
    auto* ref = Cast<TESObjectREFR>(TESForm::GetById(aForm));
    if (!ref || ref->IsDeleted())
        return Failure("no such reference");
    Json reply{{"ok", true}};
    // Capture before GetDisplayFullName. That read can refill an empty message cache.
    {
        const BSReadLockGuard guard(ref->extraData.lock);
        const auto* text =
            static_cast<const ExtraTextDisplayData*>(ref->extraData.GetByTypeUnlocked(ExtraDataType::TextDisplayData));
        if (text)
        {
            const auto* data = text->DisplayName.data;
            const auto* entry = BSStringPoolEntry::Of(data);
            reply["text"] = {{"cached", data ? data : ""},
                             {"message", text->pDisplayNameText ? text->pDisplayNameText->formID : 0},
                             {"quest", text->pOwnerQuest ? text->pOwnerQuest->formID : 0},
                             {"instance", text->iOwnerInstance},
                             {"temper", text->fTemperFactor},
                             {"custom_length", text->usCustomNameLength},
                             {"text_pointer", std::format("{:X}", reinterpret_cast<uintptr_t>(data))},
                             {"entry_flags", std::format("{:X}", entry ? entry->uiFlags : 0)}};
        }
    }
    reply["name"] = ref->GetDisplayFullName();
    return reply;
}

Json ReferenceEffects(uint32_t aForm)
{
    const auto* ref = Cast<TESObjectREFR>(TESForm::GetById(aForm));
    if (!ref || ref->IsDeleted() || !ProcessLists::Get())
        return Failure("reference or effects unavailable");
    const auto handle = ref->GetHandle().handle.iBits;
    auto effects = Json::array();
    for (const auto& row : Diagnostics::Visuals())
        if (row.target == handle || row.aim == handle)
            effects.push_back({{"shader", row.shader},
                               {"form", row.form},
                               {"target", TESObjectREFR::FormIdByHandle(row.target)},
                               {"aim_target", TESObjectREFR::FormIdByHandle(row.aim)},
                               {"finished", row.finished},
                               {"at_camera", row.camera},
                               {"attached", row.attached},
                               {"loaded", row.loaded},
                               {"in_scene", row.inScene},
                               {"hidden", row.hidden},
                               {"position", row.position},
                               {"cell", row.cell},
                               {"age", row.age},
                               {"lifetime", row.lifetime}});
    return {{"ok", true}, {"effects", std::move(effects)}};
}

Json Place(Actor& aActor)
{
    ENGINE_FUNCTION(editorLocation, 19514);
    NiPoint3 position{}, rotation{};
    TESForm* origin{};
    Json home;
    if (editorLocation(&aActor, &position, &rotation, &origin, nullptr) && origin)
        home = {{"world_or_cell", origin->formID}, {"position", {position.x, position.y, position.z}}};
    const auto view = Coop::LocalPlay::ActorStatus();
    const auto index = Diagnostics::IndexActors(view.get());
    const auto found = index.find(aActor.formID);
    const auto* cell = aActor.parentCell;
    const auto* space = aActor.GetWorldSpace();
    const auto* package = aActor.currentProcess ? aActor.GetCurrentPackage() : nullptr;
    const auto& p = aActor.position;
    static BSFixedString s_synced("bIsSynced");
    bool synced{};
    if (aActor.GetNiNode() && !aActor.IsStillLoading())
        EngineVirtual(aActor.animationGraphHolder).GetVariableBool(&s_synced, &synced);
    return {{"ok", true},
            {"home", std::move(home)},
            {"cell_attached", cell && cell->IsValid()},
            {"cell", cell ? cell->formID : 0},
            {"worldspace", space ? space->formID : 0},
            {"position", {p.x, p.y, p.z}},
            {"has_3d", aActor.GetNiNode() != nullptr},
            {"disabled", aActor.IsDisabled()},
            {"deleted", aActor.IsDeleted()},
            {"still_loading", aActor.IsStillLoading()},
            {"copy", found != index.end() && found->second.copy},
            {"package", package ? package->formID : 0},
            {"process_level", aActor.currentProcess ? int(aActor.currentProcess->processLevel) : -1},
            {"mount_point_clear", (aActor.flags2 & Actor::MOUNT_POINT_CLEAR) != 0},
            {"synced", synced},
            {"persistent", aActor.IsPersistent()},
            {"extra_package", aActor.extraData.Contains(ExtraDataType::Package)},
            {"extra_package_data", Diagnostics::HasPackageData(aActor)}};
}

Json Commanded(const Actor& aActor)
{
    const auto* middle = aActor.currentProcess ? aActor.currentProcess->middleProcess : nullptr;
    auto commanded = Json::array();
    if (middle)
        for (const auto& entry : middle->commandedActors)
            commanded.push_back(TESObjectREFR::ActorIdByHandle(entry.handle));
    return {{"ok", true},
            {"commander", middle ? TESObjectREFR::ActorIdByHandle(middle->commandingActor.handle.iBits) : 0},
            {"commanded", std::move(commanded)}};
}

Json Factions(const Actor& aActor)
{
    auto rows = Json::array();
    if (const auto* base = Cast<TESNPC>(aActor.baseForm))
        for (const auto& entry : base->actorData.factions)
            if (entry.faction)
                rows.push_back({{"faction", entry.faction->formID}, {"rank", entry.rank}, {"reference", false}});
    const BSReadLockGuard guard(aActor.extraData.lock);
    const auto* changes =
        static_cast<const ExtraFactionChanges*>(aActor.extraData.GetByTypeUnlocked(ExtraDataType::Faction));
    if (changes)
        for (const auto& entry : changes->entries)
            if (entry.faction)
                rows.push_back({{"faction", entry.faction->formID}, {"rank", entry.rank}, {"reference", true}});
    return {{"ok", true}, {"factions", std::move(rows)}};
}

Json Pools(Actor& aActor)
{
    using Mode = ActorValueOwner::ForceMode;
    auto pools = Json::array();
    for (const uint32_t index : {ActorValueInfo::kHealth, ActorValueInfo::kMagicka, ActorValueInfo::kStamina})
        pools.push_back({{"index", index},
                         {"base", EngineVirtual(aActor.actorValueOwner).GetBaseValue(index)},
                         {"permanent", aActor.GetActorPermanentValue(index)},
                         {"temporary", aActor.GetActorValueModifier(Mode::TEMPORARY, index)},
                         {"damage", aActor.GetActorValueModifier(Mode::DAMAGE, index)},
                         {"current", aActor.GetActorValue(index)}});
    return {{"ok", true}, {"pools", std::move(pools)}};
}

Json Templates(const Actor& aActor)
{
    std::vector<TESForm*> pending{aActor.baseForm};
    uint32_t original{}, selected{};
    {
        const BSReadLockGuard guard(aActor.extraData.lock);
        const auto* extra = static_cast<const ExtraLeveledCreature*>(
            aActor.extraData.GetByTypeUnlocked(ExtraDataType::LeveledCreature));
        if (extra)
        {
            original = extra->originalBase ? extra->originalBase->formID : 0;
            selected = extra->templateBase ? extra->templateBase->formID : 0;
            pending.push_back(extra->originalBase);
            pending.push_back(extra->templateBase);
        }
    }
    std::set<uint32_t> seen;
    auto rows = Json::array();
    while (!pending.empty())
    {
        auto* form = pending.back();
        pending.pop_back();
        if (!form || !seen.insert(form->formID).second)
            continue;
        const auto* npc = Cast<TESNPC>(form);
        auto* face = npc ? npc->npcTemplate : nullptr;
        auto* parent = npc ? npc->actorData.owner : nullptr;
        const auto* name = form->GetName();
        rows.push_back({{"id", form->formID},
                        {"type", static_cast<uint32_t>(form->formType)},
                        {"name", name ? name : ""},
                        {"face", face ? face->formID : 0},
                        {"template", parent ? parent->formID : 0}});
        pending.push_back(face);
        pending.push_back(parent);
    }
    return {{"ok", true}, {"original", original}, {"selected", selected}, {"forms", std::move(rows)}};
}

Json Condition(std::string_view aCommand, Actor& aActor, const Json& aRequest)
{
    ENGINE_FUNCTION(package, 21529);
    ENGINE_FUNCTION(faction, 21493);
    ENGINE_FUNCTION(relationship, 21679);
    double result{};
    if (aCommand == "is_current_package")
    {
        auto* target = Cast<TESPackage>(TESForm::GetById(aRequest.value("package", 0u)));
        if (!target || !package(&aActor, target, nullptr, &result))
            return Failure("actor package condition unavailable");
        return {{"ok", true}, {"result", result != 0.0}};
    }
    if (aCommand == "faction_rank")
    {
        auto* target = Cast<TESFaction>(TESForm::GetById(aRequest.value("faction", 0u)));
        if (!target || !faction(&aActor, target, nullptr, &result))
            return Failure("actor faction condition unavailable");
    }
    else
    {
        auto* other = Cast<Actor>(TESForm::GetById(aRequest.value("other", 0u)));
        if (!other || other->IsDeleted() || !relationship(&aActor, other, nullptr, &result))
            return Failure("relationship condition unavailable");
    }
    return {{"ok", true}, {"result", static_cast<int32_t>(result)}};
}
} // namespace

std::optional<Json> ActorFixture(std::string_view aCommand, const Json& aRequest)
{
    if (aCommand == "spell_effect")
        return SpellEffect(aRequest.value("spell", 0u), aRequest.value("effect", 0u));
    if (aCommand == "name_data")
        return NameData(aRequest.value("ref", 0u));
    if (aCommand == "reference_effects")
        return ReferenceEffects(aRequest.value("form", 0u));
    if (aCommand == "camera")
        return CameraProbe(aRequest);
    if (aCommand == "path_probe")
        return ProbePath(aRequest.value("from", 0x14u), aRequest.value("target", 0u));
    if (aCommand == "path_request")
        return Failure("path_request starts movement; use path_probe for a read-only search");
    if (aCommand == "actor")
    {
        auto row = Diagnostics::ActorSnapshot(aRequest.value("actor", 0x14u), Coop::LocalPlay::ActorStatus().get());
        if (row.is_null())
            return Failure("actor unavailable");
        return Json{{"ok", true}, {"actor", std::move(row)}};
    }
    if (aCommand != "actor_place" && aCommand != "commanded" && aCommand != "factions" && aCommand != "actor_pools" &&
        aCommand != "npc_templates" && aCommand != "combat_targets" && aCommand != "sight" &&
        aCommand != "is_current_package" && aCommand != "faction_rank" && aCommand != "relationship_rank")
        return {};
    const auto form = aRequest.value("actor", 0x14u);
    auto* actor = Cast<Actor>(TESForm::GetById(form));
    if (!actor)
        return Failure("no such actor");
    if (actor->IsDeleted())
    {
        if (aCommand == "actor_place")
            return Json{{"ok", true}, {"deleted", true}, {"has_3d", actor->GetNiNode() != nullptr}};
        return Failure("actor deleted");
    }
    const Coop::Native::Reference ref(actor->GetHandle().handle.iBits, actor, form);
    if (!ref.Get())
        return Failure("actor no longer available");
    if (aCommand == "actor_place")
        return Place(*actor);
    if (aCommand == "commanded")
        return Commanded(*actor);
    if (aCommand == "factions")
        return Factions(*actor);
    if (aCommand == "actor_pools")
        return Pools(*actor);
    if (aCommand == "npc_templates")
        return Templates(*actor);
    if (aCommand == "combat_targets")
        return CombatTargets(*actor);
    if (aCommand == "sight")
        return Sight(*actor, aRequest.value("target", 0x14u));
    return Condition(aCommand, *actor, aRequest);
}
} // namespace TestHarness
