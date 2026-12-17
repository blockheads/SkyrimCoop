#include <Combat/CombatController.h>
#include <Combat/CombatGroup.h>
#include <Forms/ActorValueInfo.h>
#include <Forms/TESNPC.h>
#include <NetImmerse/NiNode.h>
#include <Play/Runtime.h>
#include <RTTI.h>
#include <TES.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/Population.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Appearance.h>
#include <adapters/Actors/Reference.h>
#include <copy/rules/Population.h>
#include <copy/rules/Representation.h>
#include <core/Profile.h>
#include <game/Game.h>
#include <map>
#include <nlohmann/json.hpp>
#include <set>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

// Remember the last pre-join sample. Compare roots only for the same placed reference.
// This reports observed model changes. A reload which reuses the same address can escape a sample.
struct Original
{
    const void* model;
    uint32_t base;
};
std::map<uint32_t, Original> s_originals;

Json CombatStatus(const Actor& aActor)
{
    const auto form = [](uint32_t aHandle) {
        const Coop::Native::Reference actor(aHandle);
        return actor.Get() ? actor.Get()->formID : 0u;
    };
    const auto* player = PlayerCharacter::Get();
    const auto* controller = aActor.pCombatController;
    auto* group = &aActor == player ? player->combatGroup : controller ? controller->pCombatGroup : nullptr;
    Json result{{"state", aActor.GetCombatState()},
                {"target", controller ? form(controller->targetHandle) : 0u},
                {"health", aActor.GetActorValue(ActorValueInfo::kHealth)},
                {"killer", aActor.IsDead() ? form(aActor.killerHandle) : 0u},
                {"group", nullptr},
                {"enemies", Json::array()}};
    if (group)
    {
        std::vector<uint32_t> targets;
        {
            const BSReadLockGuard read(group->lock);
            for (const auto& target : group->targets)
                targets.push_back(target.targetHandle);
        }
        result["group"] = group->groupID;
        for (const auto handle : targets)
            if (const auto id = form(handle))
                result["enemies"].push_back(id);
    }
    return result;
}

Json Timings()
{
#if COOP_PROFILER
    using namespace Profile::ActorCalls;
    const auto read = [](const Counter& aCounter) {
        return Json{{"calls", aCounter.calls.load(std::memory_order_relaxed)},
                    {"ns", aCounter.nanoseconds.load(std::memory_order_relaxed)}};
    };
    return {{"level", read(level)}, {"regeneration", read(regenerate)}, {"value", read(value)},
            {"witnesses", read(witnesses)}, {"head_observation", read(headObservation)}, {"sight", read(sight)},
            {"script_method", read(scriptMethod)}, {"scene_read", read(sceneRead)}, {"package_read", read(packageRead)},
            {"npc_appearance", read(npcAppearance)}, {"height_correction", read(heightCorrection)}};
#else
    return Json::object();
#endif
}

// A temporary form number can be reused a few frames after collection. Keep the original
// handle (including its generation), never a strong reference that would pin the actor.
std::map<uint32_t, uint32_t> s_handles;
// Count only private bases we actually saw. Compare addresses, never dereference a cached pointer.
std::map<uint32_t, const TESNPC*> s_privateBases;
struct LeaveProbe
{
    bool armed{};
    uint32_t form{};
    uint64_t left{};
    uint64_t collected{};
};
LeaveProbe s_probe;

bool HandleExists(uint32_t aHandle)
{
    ENGINE_FUNCTION(resolve, 17201);
    TESObjectREFR* ref{};
    resolve(aHandle, ref);
    if (!ref)
        return false;
    ref->handleRefObject.DecRefHandle();
    return true;
}

bool StillRegistered(uint32_t aForm, uint32_t aOriginal = 0)
{
    const auto saved = s_handles.find(aForm);
    if (!aOriginal && saved != s_handles.end())
        aOriginal = saved->second;
    if (!aOriginal || HandleExists(aOriginal))
        return true;
    auto* form = TESForm::GetById(aForm);
    // A deleted actor can outlive its handle. A later user of the same number
    // gets a different handle, even when it is another actor.
    if (aForm == s_probe.form && s_probe.collected)
        return false;
    if (!form || form->formType != Actor::Type)
        return false;
    return form->IsDeleted() || static_cast<Actor*>(form)->GetHandle().handle.iBits == aOriginal;
}

Json Position(const NiPoint3& aPoint)
{
    return {aPoint.x, aPoint.y, aPoint.z};
}

const char* ModeName(Coop::ActorMode aMode)
{
    switch (aMode)
    {
    case Coop::ActorMode::Local:
        return "local";
    case Coop::ActorMode::Hidden:
        return "hidden";
    case Coop::ActorMode::Copy:
        return "copy";
    }
    return "unknown";
}

void DescribeRegistration(Json& aRow, const Coop::CopyView& aWorld, const Coop::Representation& aRecord,
                          const Coop::ActorKey& key, std::span<const Coop::GraphTime> aPlayback)
{
    aRow["subject"] = static_cast<uint64_t>(key.body.actor);
    aRow["registration"] = key.registration;
    aRow["ready"] = aRecord.ready;
    for (const auto& graph : aPlayback)
        if (graph.actor == key)
            aRow["graph_tick"] = graph.tick;
    if (const auto seen = Coop::Runtime::Ports().copies->Observe(aWorld.world, key.body.actor))
    {
        const auto& expected = aRecord.record.actor;
        aRow["race"] = seen->looks.race;
        aRow["looks"] = seen->looks == expected.looks;
        aRow["outfit"] = seen->inventory == expected.inventory;
        aRow["hands"] = seen->hands == expected.hands;
        const bool same = Coop::SameCondition(seen->state, expected.state);
        aRow["state"] = same;
        if (!same)
        {
            const auto pool = [](const Coop::ActorPool& aPool) {
                return Json{aPool.permanent, aPool.temporary, aPool.current};
            };
            const auto values = [&pool](const Coop::ActorCondition& aState) {
                return Json{{"level", aState.level},           {"health", pool(aState.health)},
                            {"magicka", pool(aState.magicka)}, {"stamina", pool(aState.stamina)},
                            {"alpha", aState.alpha},           {"drawn", aState.drawn},
                            {"sneak", aState.sneaking},        {"dead", aState.dead}};
            };
            aRow["observed"] = values(seen->state);
            aRow["expected"] = values(expected.state);
        }
        aRow["process"] = seen->process;
    }
}
} // namespace

void LeaveOnFirstCopy()
{
    s_probe = {.armed = true};
}

bool SawFirstCopy(uint64_t aFrame)
{
    if (s_probe.form && !s_probe.collected && !StillRegistered(s_probe.form))
        s_probe.collected = aFrame;
    if (!s_probe.armed)
        return false;
    const auto view = Coop::LocalPlay::ActorStatus();
    if (!view)
        return false;
    for (const auto& [id, report] : view->actors)
    {
        if (!report.record.player || !report.binding)
            continue;
        auto* actor = Cast<Actor>(TESForm::GetById(report.binding->form));
        if (!actor || !actor->IsTemporary() || actor->IsDeleted())
            continue;
        s_handles[actor->formID] = actor->GetHandle().handle.iBits;
        s_probe = {.form = actor->formID, .left = aFrame};
        return true;
    }
    return false;
}

Json Departure(const Json& aRequest, uint64_t aFrame)
{
    auto forms = aRequest.value("forms", std::vector<uint32_t>{});
    const auto handles = aRequest.value("handles", Json::object());
    if (s_probe.form)
        forms.push_back(s_probe.form);
    Json remaining = Json::array();
    Json reused = Json::array();
    for (const auto id : forms)
    {
        const bool registered = StillRegistered(id, handles.value(std::to_string(id), 0u));
        auto* form = TESForm::GetById(id);
        if (registered)
            remaining.push_back(
                {{"form", id}, {"deleted", form && form->IsDeleted()}, {"disabled", form && form->IsDisabled()}});
        else if (form)
            reused.push_back({{"id", id}, {"type", static_cast<uint8_t>(form->formType)}});
    }
    return {{"ok", true},
            {"first_copy", s_probe.form},
            {"left_frame", s_probe.left},
            {"collected_frame", s_probe.collected},
            {"frames", aFrame},
            {"remaining", std::move(remaining)},
            {"reused", std::move(reused)}};
}

Json Population(uint64_t aFrames, int64_t aFrameMs)
{
    const auto* lists = ProcessLists::Get();
    if (!lists || !Coop::Runtime::Ready())
        return {{"ok", false}, {"error", "world unavailable"}};
    const auto* registry = static_cast<const Coop::Native::ActorCopies*>(Coop::Runtime::Ports().copies);
    const auto view = Coop::LocalPlay::ActorStatus();
    const auto played = Coop::LocalPlay::Played();
    std::set<uint32_t> handles;
    for (const auto* list : {&lists->highActorHandleArray, &lists->middleHighActorHandleArray})
        if (list && list->data && list->length)
            handles.insert(list->data, list->data + list->length);
    if (!view)
        s_originals.clear();
    uint32_t changedModels{};
    Json actors = Json::array();
    for (const auto handle : handles)
    {
        const Coop::Native::Reference ref(handle);
        auto* actor = ref.Get();
        auto* npc = actor ? Cast<TESNPC>(actor->baseForm) : nullptr;
        if (!npc || actor->formID == 0x14 || actor->IsDisabled())
            continue;
        const auto mode = registry->Mode(actor);
        if (mode == Coop::ActorMode::Copy && actor->IsTemporary())
        {
            s_handles[actor->formID] = handle;
            if (npc->IsTemporary())
                s_privateBases[npc->formID] = npc;
        }
        const auto* model = actor->GetNiNode();
        if (!model && mode == Coop::ActorMode::Local)
            continue;
        const auto base = Coop::Native::NpcLooks(*npc).base;
        if (!view && model && !actor->IsTemporary())
            s_originals.emplace(actor->formID, Original{model, base});
        const auto original = s_originals.find(actor->formID);
        const bool changed =
            mode == Coop::ActorMode::Copy && model && original != s_originals.end() && original->second.model != model;
        if (changed)
            ++changedModels;
        Json row{{"form", actor->formID},
                 {"handle", handle},
                 {"base_form", npc->formID},
                 {"flags", actor->formFlags},
                 {"game_flags", actor->inGameFormFlags},
                 {"change_flags", actor->GetChangeFlags()},
                 {"deleted", actor->IsDeleted()},
                 {"model_changed", changed},
                 {"base", base},
                 {"before_base", original != s_originals.end() ? original->second.base : 0},
                 {"mode", ModeName(mode)},
                 {"position", Position(actor->position)},
                 {"yaw", actor->rotation.z},
                 {"model", model != nullptr},
                 {"root", model ? Position(model->world.translate) : Json(nullptr)},
                 {"dead", actor->IsDead()},
                 {"combat", CombatStatus(*actor)},
                 {"sit", actor->actorState.GetSitSleepState()},
                 {"subject", 0},
                 {"ready", false},
                 {"registration", 0},
                 {"graph_tick", 0}};
        if (view && mode == Coop::ActorMode::Local)
        {
            const auto id = Coop::NpcSubject(actor->formID);
            if (view->actors.contains(id))
            {
                row["subject"] = static_cast<uint64_t>(id);
                row["ready"] = model != nullptr;
            }
        }
        if (view && mode == Coop::ActorMode::Copy)
            for (const auto& [id, record] : view->actors)
                if (record.binding && record.binding->form == actor->formID)
                {
                    DescribeRegistration(row, *view, record, *record.binding, played);
                    break;
                }
        actors.push_back(std::move(row));
    }
    std::erase_if(s_privateBases, [](const auto& aRow) { return TESForm::GetById(aRow.first) != aRow.second; });
    const auto* player = PlayerCharacter::Get();
    const auto lost = Coop::LocalPlay::LostCombatWork();
    const auto hits = Coop::LocalPlay::SpellCounts();
    const auto waits = Coop::LocalPlay::ReadCopyWaits();
    const auto motion = Coop::LocalPlay::SentMotion();
    const auto objects = Coop::LocalPlay::ReadObjects();
    return {{"ok", true},
            {"registered_private_bases", s_privateBases.size()},
            {"leveled_picks", registry->LeveledPicks()},
            {"copy_waits",
             {{"count", waits.count},
              {"oldest_ms", waits.oldestMs},
              {"timeouts", waits.timeouts},
              {"draw_corrections", waits.drawCorrections},
              {"owner_away", waits.ownerAway},
              {"owner_away_longest_ms", waits.ownerAwayLongestMs}}},
            {"sent_motion", {{"samples", motion.samples}, {"bytes", motion.bytes}}},
            {"package_changes", view ? view->packageChanges : 0},
            {"package_only", view ? view->packageOnly : 0},
            {"cell_loads", objects.host.cellLoads},
            {"sleeping_cell_reads", objects.host.sleepingCellReads},
            {"spell_landings",
             {{"unsupported", hits.unsupported},
              {"rejected", hits.rejected},
              {"stale", hits.stale},
              {"expired", hits.expired},
              {"refused", hits.refused},
              {"applied", hits.applied},
              {"trained", hits.trained},
              {"skipped_perks", hits.skippedPerks}}},
            {"expired_combat", {{"strikes", lost.strikes}, {"groups", lost.groups}, {"credits", lost.credits}}},
            {"actors", std::move(actors)},
            {"party_combat", Coop::LocalPlay::PartyInCombat()},
            {"player_combat", player && player->IsFlaggedInCombat()},
            {"player_fight", player ? CombatStatus(*player) : Json(nullptr)},
            {"frames", aFrames},
            {"frame_ms", aFrameMs},
            {"changed_models", changedModels},
            {"sent", Coop::LocalPlay::SentBytes()},
            {"actor_calls", Timings()},
            {"pending_clips", Coop::Runtime::PendingClips().pending}};
}
} // namespace TestHarness
