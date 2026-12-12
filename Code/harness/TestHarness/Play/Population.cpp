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
#include <game/Game.h>
#include <nlohmann/json.hpp>
#include <set>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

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
        aRow["looks"] = seen->looks == expected.looks;
        aRow["outfit"] = seen->inventory == expected.inventory;
        aRow["hands"] = seen->hands == expected.hands;
        aRow["state"] = seen->state == expected.state;
        if (seen->state != expected.state)
        {
            const auto values = [](const Coop::ActorCondition& aState) {
                return Json{{"level", aState.level},     {"health", aState.health}, {"magicka", aState.magicka},
                            {"stamina", aState.stamina}, {"alpha", aState.alpha},   {"drawn", aState.drawn},
                            {"sneak", aState.sneaking},  {"dead", aState.dead}};
            };
            aRow["observed"] = values(seen->state);
            aRow["expected"] = values(expected.state);
        }
        aRow["process"] = seen->process;
    }
}
} // namespace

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
    Json actors = Json::array();
    for (const auto handle : handles)
    {
        const Coop::Native::Reference ref(handle);
        auto* actor = ref.Get();
        auto* npc = actor ? Cast<TESNPC>(actor->baseForm) : nullptr;
        if (!npc || actor->formID == 0x14 || actor->IsDisabled())
            continue;
        const auto mode = registry->Mode(actor);
        const auto* model = actor->GetNiNode();
        if (!model && mode == Coop::ActorMode::Local)
            continue;
        Json row{{"form", actor->formID},
                 {"base", Coop::Native::NpcLooks(*npc).base},
                 {"mode", ModeName(mode)},
                 {"position", Position(actor->position)},
                 {"yaw", actor->rotation.z},
                 {"model", model != nullptr},
                 {"root", model ? Position(model->world.translate) : Json(nullptr)},
                 {"dead", actor->IsDead()},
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
    return {{"ok", true},
            {"actors", std::move(actors)},
            {"frames", aFrames},
            {"frame_ms", aFrameMs},
            {"hidden_reloads", registry->HiddenReloads()},
            {"pending_clips", Coop::Runtime::PendingClips().pending}};
}
} // namespace TestHarness
