#include <AI/AIProcess.h>
#include <Camera/PlayerCamera.h>
#include <Forms/TESQuest.h>
#include <Forms/TESTopicInfo.h>
#include <Functions/Actor.h>
#include <Interface/FxDelegateArgs.h>
#include <Interface/IMenu.h>
#include <Interface/Menus/ItemMenus.h>
#include <Interface/UI.h>
#include <Misc/MenuTopicManager.h>
#include <Play/Runtime.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TestHarness/Play/DialogueStatus.h>
#include <TestHarness/Play/LocalPlay.h>
#include <Values/Conversation.h>
#include <copy/CopyTypes.h>
#include <copy/rules/Population.h>
#include <adapters/Actors/Reference.h>
#include <chrono>
#include <limits>
#include <nlohmann/json.hpp>
#include <utility>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;
Json s_last;
Json s_changes = Json::array();

uint32_t Id(const TESForm* apForm)
{
    return apForm ? apForm->formID : 0;
}

int32_t Number(const GFxMovie* apMovie, const char* apPath)
{
    GFxValue value{};
    if (!apMovie || !apMovie->GetVariable(&value, apPath))
        return -1;
    if ((value.type & GFxValue::kTypeMask) == GFxValue::kBoolean)
        return value.value.boolean ? 1 : 0;
    if ((value.type & GFxValue::kTypeMask) == GFxValue::kNumber)
        return static_cast<int32_t>(value.value.number);
    return -1;
}

Json Selection(const MenuTopicManager::Dialogue* apLine)
{
    return {{"info", apLine ? Id(apLine->parentTopicInfo) : 0},
            {"choices", apLine && apLine->hasChoices && !apLine->notChoices}};
}

// Sample the same bearing query as PlayerControls on demand, never as part of the frame trace.
Json Viewer(Actor* apSpeaker)
{
    auto* player = PlayerCharacter::Get();
    auto* camera = PlayerCamera::Get();
    if (!player || !camera)
        return nullptr;
    const auto& p = player->position;
    Json viewer{{"position", {p.x, p.y, p.z}}, {"yaw", player->rotation.z}, {"first_person", camera->IsFirstPerson()}};
    if (apSpeaker && apSpeaker->currentProcess && apSpeaker->GetNiNode())
    {
        ENGINE_FUNCTION(angle, 40498);
        viewer["look_limited"] = angle(player) != std::numeric_limits<float>::max();
        const auto& s = apSpeaker->position;
        viewer["speaker"] = {s.x, s.y, s.z};
    }
    return viewer;
}
} // namespace

Json DialogueStatus(uint64_t aFrame)
{
    auto* manager = MenuTopicManager::Get();
    auto* ui = UI::Get();
    if (!manager || !ui)
        return {{"ok", false}, {"error", "No dialogue manager"}};
    const bool open = ui->GetMenuOpen("Dialogue Menu");
    const auto* menu = open ? ui->FindMenuByName("Dialogue Menu") : nullptr;
    const auto* movie = menu ? menu->uiMovie : nullptr;
    const auto index = Number(movie, "_root.DialogueMenu_mc.TopicList.selectedEntry.topicIndex");
    Json options = Json::array();
    uint32_t cursor{};
    for (const auto* option : manager->Options())
    {
        const auto* text = option->topicText.AsAscii();
        if (index >= 0 && static_cast<size_t>(index) == options.size())
            cursor = Id(option->parentTopic);
        options.push_back({{"topic", Id(option->parentTopic)},
                           {"text", text ? text : ""},
                           {"info", Id(option->parentTopicInfo)},
                           {"quest", Id(option->parentQuest)}});
    }
    ENGINE_FUNCTION(talking, 37266);
    const Coop::Native::Reference speaker(manager->speaker);
    const auto current = Coop::LocalPlay::ConversationStatus();
    // Characters can share a name. Keep the player numbers behind each displayed choice.
    Json choices = Json::array();
    for (const auto& row : current.rows)
        choices.push_back({{"topic", row.line.topic}, {"info", row.line.info}, {"eligible", row.eligible}});
    return {{"ok", true},
            {"frame", aFrame},
            {"viewer", aFrame ? Viewer(speaker.Get()) : Json{}},
            {"menu", open},
            {"open", manager->menuOpen},
            {"speaker", Id(speaker.Get())},
            {"speaker_talking", speaker.Get() && speaker.Get()->currentProcess && talking(speaker.Get())},
            {"last_speaker", TESObjectREFR::ActorIdByHandle(manager->lastSpeaker)},
            {"skip_head", manager->skipHeadResponse},
            {"current_info", Id(manager->currentTopicInfo)},
            {"root_info", Id(manager->rootTopicInfo)},
            {"last_info", Id(manager->lastTopicInfo)},
            {"picked", Selection(manager->selectedResponseNode ? manager->selectedResponseNode->data : nullptr)},
            {"last_selected", Selection(manager->lastSelectedDialogue)},
            {"flags",
             {{"force_goodbye", manager->forceGoodbye},
              {"shut_menu", manager->shutMenu},
              {"can_skip", manager->canSkip},
              {"menu_open", manager->menuOpen},
              {"advance_in_progress", manager->advanceInProgress},
              {"line_skipped", manager->lineSkipped}}},
            {"options", options},
            {"choices", choices},
            {"swf",
             {{"state", Number(movie, "_root.DialogueMenu_mc.eMenuState")},
              {"allow_progress", Number(movie, "_root.DialogueMenu_mc.bAllowProgress")},
              {"faded_in", Number(movie, "_root.DialogueMenu_mc.bFadedIn")},
              {"selected", Number(movie, "_root.DialogueMenu_mc.TopicList.selectedIndex")},
              {"cursor", cursor},
              {"cursor_index", index}}},
            {"shared",
             {{"speaker", static_cast<uint64_t>(current.speaker.actor)},
              {"life", current.speaker.life},
              {"id", current.turn.conversation},
              {"step", current.turn.step},
              {"list", current.turn.list},
              {"response", current.turn.response},
              {"forced", current.forced},
              {"target", current.target},
              {"participants", current.participants},
              {"highlight", current.highlight},
              {"picked", current.picked}}}};
}

Json FollowerStatus(uint32_t aForm)
{
    const auto view = Coop::LocalPlay::ActorStatus();
    const auto* actor = Cast<Actor>(TESForm::GetById(aForm));
    if (!view || !actor || actor->IsDeleted())
        return {{"ok", true}, {"ready", false}};
    const auto local = view->here == view->host;
    Coop::ActorLife body;
    for (const auto& [id, row] : view->actors)
        if (!row.record.player && (local ? id == Coop::NpcSubject(aForm) : row.binding && row.binding->form == aForm))
        {
            body = row.record.actor.body;
            break;
        }
    const auto state = Coop::LocalPlay::FollowerStatus(body);
    auto* quest = local ? Cast<TESQuest>(TESForm::GetById(0x750ba)) : nullptr;
    const auto* process = actor->currentProcess;
    const auto* menu = UI::Get();
    const auto handle = menu && menu->GetMenuOpen("ContainerMenu") ? ContainerMenu::GetTargetRefHandle() : 0u;
    return {{"ok", true},
            {"ready", body != Coop::ActorLife{}},
            {"player", static_cast<uint64_t>(view->local.actor)},
            {"subject", static_cast<uint64_t>(body.actor)},
            {"life", body.life},
            {"member", state.member},
            {"leader", static_cast<uint64_t>(state.leader.actor)},
            {"waiting", state.waiting},
            {"teammate", (actor->flags1 & Actor::kPlayerTeammate) != 0},
            {"wait_value", actor->GetActorValue(95)},
            {"restarts", Coop::Runtime::FollowRestarts()},
            {"sneaking", actor->actorState.IsSneaking()},
            {"following", process ? TESObjectREFR::ActorIdByHandle(process->followTarget) : 0u},
            {"trade", handle ? TESObjectREFR::ActorIdByHandle(handle) : 0u},
            {"human", quest ? Id(quest->GetAliasedRef(0)) : 0u},
            {"animal", quest ? Id(quest->GetAliasedRef(1)) : 0u}};
}

void ObserveDialogue()
{
    const auto* ui = UI::Get();
    const bool open = ui && ui->GetMenuOpen("Dialogue Menu") && Coop::Runtime::Ready();
    if (!open && s_last.is_null())
        return;
    Json state{{"menu", false}};
    if (open)
    {
        const auto read = DialogueStatus(0);
        if (!read.at("ok").get<bool>())
            return;
        const auto& swf = read.at("swf");
        Json rows = Json::array();
        for (const auto& row : read.at("options"))
            rows.push_back({row.at("topic"), row.at("info"), row.at("text")});
        state = {{"menu", true},    {"speaker", read.at("shared").at("speaker")}, {"shown", swf.at("state") == 1},
                 {"options", rows}, {"cursor", swf.at("cursor_index")},           {"info", read.at("current_info")}};
    }
    if (state == s_last)
        return;
    s_last = open ? state : Json{};
    state["t"] =
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count();
    if (s_changes.size() == 4096)
        s_changes.erase(s_changes.begin());
    s_changes.push_back(std::move(state));
}

Json TakeDialogueTrace()
{
    return {{"ok", true}, {"entries", std::exchange(s_changes, Json::array())}};
}

bool ForceGreet(uint32_t aForm)
{
    ENGINE_FUNCTION(start, 37200);
    auto* actor = Cast<Actor>(TESForm::GetById(aForm));
    return actor && actor->currentProcess && start(actor, true, true, nullptr);
}
} // namespace TestHarness
