#include <Events.h>
#include <Forms/TESQuest.h>
#include <Play/Inputs.h>
#include <Play/Runtime.h>
#include <PlayerCharacter.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/QuestStatus.h>
#include <TestHarness/Play/StoryProbes.h>
#include <game/Game.h>
#include <game/GameInput.h>
#include <quests/QuestInput.h>
#include <nlohmann/json.hpp>

namespace TestHarness
{
nlohmann::json QuestStatus(const nlohmann::json& aRequest)
{
    using Json = nlohmann::json;
    if (aRequest.value("stop", false))
    {
        StopQuestStatus();
        return {{"ok", true}};
    }
    const auto form = aRequest.value("quest", 0u);
    auto* journal = Coop::Runtime::Ports().quests;
    auto* player = PlayerCharacter::Get();
    auto* events = EventDispatcherManager::Get();
    if (!form || !journal || !player || !events)
        return {{"ok", false}, {"error", "expected a loaded game and a quest form"}};
    const auto record = journal->Read(form);
    if (!record)
        return {{"ok", false}, {"error", "unknown quest"}};
    if (aRequest.value("arm", false))
        ArmQuestStatus(*events);
    Json objectives = Json::array(), roles = Json::array(), history = Json::array();
    for (const auto& objective : record->objectives)
        objectives.push_back({objective.index, objective.state});
    Json native = Json::array();
    const auto game = Coop::Runtime::ActionInput();
    const auto input = game ? game->quests.load() : nullptr;
    for (const auto& role : record->roles)
    {
        const bool location = role.kind == Coop::RoleKind::Location;
        auto ref = role.target.form;
        if (ref)
            native.push_back({role.slot, location, ref});
        if (input)
            if (const auto visible = input->Role(form, role.slot))
                ref = location ? visible->location : TESObjectREFR::FormIdByHandle(visible->handle);
        if (ref && ref < 0xff000000)
            roles.push_back({role.slot, location, ref});
    }
    const auto snapshot = Coop::LocalPlay::ReadQuestSnapshot();
    Json running;
    // One host sample after admission. Never scan the installed quests on each status poll.
    if (aRequest.value("census", false) && input && input->host)
    {
        uint32_t count{};
        for (const auto id : journal->Quests())
            if (const auto flags = journal->Flags(id); flags && (*flags & Coop::kQuestStarted) && input->Shared(id))
                ++count;
        running = count;
    }
    const auto log = journal->History();
    for (const auto& entry : log)
        if (entry.quest == form)
            history.push_back({entry.index, entry.value});
    uint32_t listed{};
    for (const auto& row : player->objectives)
        if (row.instance && row.instance->quest && row.instance->quest->formID == form)
            ++listed;
    Json handles = Json::array();
    if (game)
        if (const auto scripts = game->ActiveScripts())
        {
            const auto view = scripts->View();
            for (const auto& person : view->party)
                if (person.handle)
                    handles.push_back(person.handle);
        }
    const auto* location = player->GetCurrentLocation();
    Json result{{"ok", true}, {"flags", record->flags}, {"stage", record->stage}, {"done", record->done},
                {"objectives", objectives}, {"listed", listed}, {"roles", roles}, {"history", history},
                {"journal_length", log.size()}, {"snapshot_bytes", snapshot.bytes}, {"snapshot_pages", snapshot.pages},
                {"snapshot_records", snapshot.records}, {"snapshot_history", snapshot.history},
                {"snapshot_role_records", snapshot.withRoles}, {"shared_running", running},
                {"native_roles", native}, {"copies", handles}, {"player_handle", journal->PlayerHandle()},
                {"player_location", location ? location->formID : 0u}};
    ReadQuestTrace(result, form);
    return result;
}
} // namespace TestHarness
