#include <DynamicPersistence.h>
#include <ExtraData/ExtraOwnership.h>
#include <Forms/BGSLocation.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Functions/Forms.h>
#include <Play/Inputs.h>
#include <RTTI.h>
#include <algorithm>
#include <cfloat>
#include <TestHarness/Play/QuestFixtures.h>
#include <game/GameInput.h>
#include <quests/QuestInput.h>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

Json Failure(const char* apReason)
{
    return {{"ok", false}, {"error", apReason}};
}

uint32_t Owner(TESForm* apForm)
{
    const ExtraDataList* extra = nullptr;
    if (const auto* ref = Cast<TESObjectREFR>(apForm))
        extra = &ref->extraData;
    else if (const auto* cell = Cast<TESObjectCELL>(apForm))
        extra = &cell->extraData;
    if (!extra)
        return 0;
    const BSReadLockGuard guard(extra->lock);
    const auto* row = static_cast<const ExtraOwnership*>(extra->GetByTypeUnlocked(ExtraDataType::Ownership));
    return row && row->owner ? row->owner->formID : 0;
}

Json Form(const Json& aRequest, bool aChange)
{
    auto* form = TESForm::GetById(aRequest.value("form", 0u));
    if (!form)
        return Failure("no such form");
    if (aChange)
    {
        ENGINE_FUNCTION(learn, 14639);
        learn(form, aRequest.value("known", false));
        if (aRequest.contains("unlocked"))
        {
            ENGINE_FUNCTION(unlock, 14640);
            unlock(form, aRequest.at("unlocked").get<bool>());
        }
        return {{"ok", true}};
    }
    const auto* name = form->GetName();
    Json row{{"ok", true}, {"type", static_cast<uint8_t>(form->formType)}, {"name", name ? name : ""},
             {"owner", Owner(form)}, {"known", (form->formFlags & 0x40) != 0},
             {"unlocked", (form->formFlags & TESForm::UNLOCKED) != 0}};
    // A base without a face of its own shares one block (369711): a write through it reaches every such base.
    if (const auto* npc = Cast<TESNPC>(form); npc && npc->faceMorphs)
        row["face_morphs"] = {{"shared", npc->faceMorphs == TESNPC::SharedFaceMorphs()},
                              {"unset", std::ranges::all_of(npc->faceMorphs->option, [](float aValue) { return aValue == FLT_MAX; })}};
    return row;
}

Json Alias(TESQuest& aQuest, const BGSBaseAlias& aAlias, const Coop::QuestInput* apInput)
{
    const auto slot = aAlias.aliasId;
    const bool reference = aQuest.GetRefAlias(slot) != nullptr;
    const auto* ref = reference ? aQuest.GetAliasedRef(slot) : nullptr;
    const auto* place = reference ? nullptr : aQuest.GetAliasedLocation(slot);
    const auto native = ref ? ref->formID : 0u;
    auto shown = native;
    auto location = place ? place->formID : 0u;
    if (apInput)
        if (const auto role = apInput->Role(aQuest.formID, slot))
        {
            shown = role->handle ? TESObjectREFR::FormIdByHandle(role->handle) : 0;
            location = role->location;
            if (shown != native)
                ref = shown ? Cast<TESObjectREFR>(TESForm::GetById(shown)) : nullptr;
        }
    const auto* name = aAlias.name.AsAscii();
    return {{"id", slot}, {"name", name ? name : ""}, {"ref", shown}, {"native_ref", native},
            {"fill_type", aAlias.fillType}, {"base", ref && ref->baseForm ? ref->baseForm->formID : 0u},
            {"location", location}};
}

Json Inspect(TESQuest& aQuest)
{
    Json stages = Json::array(), objectives = Json::array(), aliases = Json::array();
    for (const auto* stage : aQuest.stages)
        if (stage)
            stages.push_back({stage->stageIndex, stage->IsDone()});
    for (const auto* objective : aQuest.objectives)
        if (objective)
            objectives.push_back({objective->index, objective->state});
    const auto game = Coop::Runtime::ActionInput();
    const auto input = game ? game->quests.load() : nullptr;
    for (const auto* alias : aQuest.aliases)
        if (alias)
            aliases.push_back(Alias(aQuest, *alias, input.get()));
    return {{"ok", true}, {"flags", aQuest.flags}, {"current_stage", aQuest.currentStage},
            {"already_run", aQuest.alreadyRun}, {"start_event", aQuest.startEvent},
            {"stages", stages}, {"objectives", objectives}, {"aliases", aliases}};
}

Json Force(TESQuest& aQuest, const Json& aRequest)
{
    const auto slot = aRequest.at("alias").get<uint32_t>();
    if (!aQuest.GetRefAlias(slot))
        return Failure("no reference alias in this slot");
    auto* ref = TESObjectREFR::LoadFromPlugin(aRequest.at("ref").get<uint32_t>(), aRequest.value("parent", 0u),
                                             aRequest.value("x", int16_t{}), aRequest.value("y", int16_t{}), &aQuest);
    if (!ref)
        return Failure("the reference could not be loaded");
    aQuest.ForceRefIntoAlias(slot, ref);
    return {{"ok", true}};
}

Json Persistence(const Json& aRequest, bool aPromote)
{
    auto* manager = BGSDynamicPersistenceManager::Get();
    auto* ref = Cast<TESObjectREFR>(TESForm::GetById(aRequest.at("ref").get<uint32_t>()));
    auto* owner = TESForm::GetById(aRequest.at("owner").get<uint32_t>());
    if (!manager || !ref || !owner)
        return Failure("no such reference or owner");
    if (aPromote)
        return {{"ok", manager->Promote(ref, owner)}};
    return {{"ok", true}, {"let_go", manager->Demote(ref, owner)}};
}
} // namespace

std::optional<nlohmann::json> QuestFixture(std::string_view aCommand, const Json& aRequest)
{
    if (aCommand == "form" || aCommand == "form_known")
        return Form(aRequest, aCommand == "form_known");
    if (aCommand == "demote_reference" || aCommand == "promote_reference")
        return Persistence(aRequest, aCommand == "promote_reference");
    if (aCommand != "quest" && aCommand != "quest_force_alias" && aCommand != "quest_allow_rerun")
        return {};
    auto* quest = Cast<TESQuest>(TESForm::GetById(aRequest.value("quest", 0u)));
    if (!quest)
        return Failure("no such quest");
    if (aCommand == "quest")
        return Inspect(*quest);
    if (aCommand == "quest_force_alias")
        return Force(*quest, aRequest);
    quest->alreadyRun = false;
    return Json{{"ok", true}};
}
} // namespace TestHarness
