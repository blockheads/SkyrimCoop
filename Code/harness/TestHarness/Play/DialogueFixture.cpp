#include <Components/TESCondition.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESTopic.h>
#include <Forms/TESTopicInfo.h>
#include <Functions/Actor.h>
#include <Functions/Forms.h>
#include <Functions/Interface.h>
#include <Interface/FxDelegateArgs.h>
#include <Interface/IMenu.h>
#include <Interface/UI.h>
#include <Misc/MenuTopicManager.h>
#include <Play/Inputs.h>
#include <Play/Online.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TestHarness/Play/DialogueFixture.h>
#include <TestHarness/Play/DialogueStatus.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/Menus.h>
#include <Values/Conversation.h>
#include <Values/Screen.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Dialogue/LineJudgement.h>
#include <game/GameInput.h>
#include <scenes/SceneCallbacks.h>
#include <scripts/rules/Invocation.h>
#include <set>
#include <string>
#include <utility>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

Json Failure(const char* apReason)
{
    return {{"ok", false}, {"error", apReason}};
}

bool ValidNumbers(const Json& aRequest)
{
    for (const auto* field : {"info", "topic", "speaker", "player", "index"})
        if (const auto it = aRequest.find(field); it != aRequest.end() &&
            (!it->is_number_integer() || it->get<uint64_t>() > UINT32_MAX))
            return false;
    return true;
}

Json Responses(TESTopicInfo& aInfo)
{
    const auto* data = &aInfo;
    std::set<const TESTopicInfo*> visited;
    while (data->dataInfo)
    {
        if (!visited.insert(data).second || data->dataInfo->IsDeleted())
            return Failure("invalid shared response chain");
        data = data->dataInfo;
    }

    ENGINE_FUNCTION(load, 25626);
    ENGINE_FUNCTION(release, 25587);
    TESTopicInfo::ResponseData* list{};
    load(&aInfo, &list);
    Json texts = Json::array();
    for (const auto* row = list; row; row = row->next)
        texts.push_back(row->text ? row->text : "");
    release(&list);
    return {{"ok", true}, {"data_info", data->formID}, {"file_offset", data->fileOffset}, {"texts", std::move(texts)}};
}

Json Conditions(const TESTopicInfo& aInfo, Actor& aSpeaker, Actor& aCharacter)
{
    Json rows = Json::array();
    for (const auto* test = aInfo.objConditions.pHead; test; test = test->next)
    {
        const auto& rhs = test->comparison;
        const float value = !test->flags.global ? rhs.value : rhs.global ? rhs.global->f : 0.f;
        ConditionCheckParams params{&aSpeaker, &aCharacter, aInfo.parentTopic->ownerQuest};
        // Which parameter is the player or the judged character (pointers compared, never read).
        Json refs = Json::array();
        for (const auto* param : test->params)
            refs.push_back(param == PlayerCharacter::Get() ? "player" : param == &aCharacter ? "character"
                              : param == &aSpeaker                ? "speaker"
                                                                  : (param ? "other" : "none"));
        rows.push_back({{"function", test->function}, {"op", static_cast<uint8_t>(test->flags.opCode)},
                        {"or", test->flags.isOr != 0}, {"run_on", static_cast<uint8_t>(test->runOn)},
                        {"aliases", test->flags.usesAliases != 0}, {"swap", test->flags.swapTarget != 0},
                        {"params", std::move(refs)}, {"comparison", value}, {"true", test->IsTrue(params)}});
    }
    return {{"ok", true}, {"conditions", std::move(rows)}};
}

// The topic's lines in its order, as 25544 walks them: flags, Skyrim's player's said-recently (40694), 25615.
Json Lines(const TESTopic& aTopic, Actor& aSpeaker, Actor& aCharacter)
{
    ENGINE_FUNCTION(passes, 25615);
    ENGINE_FUNCTION(saidRecently, 40694);
    Json rows = Json::array();
    for (uint32_t i = 0; i < aTopic.numTopicInfos; ++i)
    {
        auto* info = aTopic.topicInfos[i];
        if (!info)
            continue;
        bool deferred = false;
        rows.push_back({{"info", info->formID}, {"flags", info->flags}, {"said_once", info->saidOnce},
                        {"reset", info->timeUntilReset}, {"said_recently", saidRecently(PlayerCharacter::Get(), info)},
                        {"passes", passes(info, &deferred, &aSpeaker, &aCharacter)}});
    }
    return {{"ok", true}, {"topic_flags", aTopic.topicFlags}, {"lines", std::move(rows)}};
}

Json Judge(const Json& aRequest, TESTopicInfo* apInfo, const Coop::GameInput* apInput)
{
    auto* topic = apInfo ? apInfo->parentTopic : Cast<TESTopic>(TESForm::GetById(aRequest.value("topic", 0u)));
    auto* speaker = Cast<Actor>(TESForm::GetById(aRequest.value("speaker", 0u)));
    auto* character = Cast<Actor>(TESForm::GetById(aRequest.value("player", 0x14u)));
    if (!topic || topic->IsDeleted() || !speaker || speaker->IsDeleted() || !character || character->IsDeleted())
        return Failure("no such topic, speaker or player");
    const GamePtr<Actor> heldSpeaker(speaker);
    const GamePtr<Actor> heldCharacter(character);

    Coop::LineCause candidate;
    if (apInput)
    {
        const auto calls = apInput->ActiveScripts();
        const auto view = calls ? calls->View() : nullptr;
        if (!view || view->local != view->host)
            return Failure("judge party dialogue on the host");
        const auto* member = Coop::ScriptPlayer(*view, character->formID);
        if (!member)
            return Failure("the selected character is unavailable: not a player's character");
        if (!member->alive)
            return Failure("the selected character is unavailable: dead");
        if (member->travelling)
            return Failure("the selected character is unavailable: travelling");
        if (member->player != view->local && (!member->handle || member->handle != character->GetHandle().handle.iBits))
            return Failure("the selected character is unavailable: its player is on another body");
        candidate.player = member->player;
        candidate.character = member->body;
        if (const auto it = view->targets.find(speaker->formID); it != view->targets.end())
            candidate.speaker = it->second;
    }
    else if (character != PlayerCharacter::Get())
        return Failure("only the local player is available");

    const Coop::Native::LineJudgement judging(*topic, *speaker, *character, candidate);
    if (apInfo)
        return Conditions(*apInfo, *speaker, *character);
    if (aRequest.value("lines", false))
        return Lines(*topic, *speaker, *character);
    const auto* line = topic->LineFor(speaker, character);
    return {{"ok", true}, {"line", line ? line->formID : 0u}};
}

Json Pick(uint32_t aIndex, bool aInParty)
{
    // Match the harness's menu_takes_pick. A background manager has no local vote.
    const auto state = DialogueStatus(0);
    if (!state.value("menu", false) || state.value("speaker_talking", true) || state["swf"]["state"] != 1 ||
        state["swf"]["allow_progress"] != 1)
        return Failure("the dialogue menu is not taking picks");
    auto* ui = UI::Get();
    auto* menu = ui && !ui->closingAllMenus ? ui->FindMenuByName("Dialogue Menu") : nullptr;
    auto* manager = MenuTopicManager::Get();
    if (!menu || !menu->uiMovie || !manager || manager->shutMenu || manager->closeInProgress)
        return Failure("no active dialogue menu");
    const Coop::Native::Reference speaker(manager->speaker);
    if (!speaker.Get() || !speaker.Get()->currentProcess || speaker.Get()->formID != state.value("speaker", 0u))
        return Failure("dialogue speaker unavailable");
    const auto options = manager->Options();
    if ((aInParty && aIndex >= Coop::kDialogueRows) || aIndex >= options.size() || options[aIndex]->hidden ||
        !options[aIndex]->parentTopicInfo)
        return Failure("no such visible dialogue option");

    // TopicClicked uses the displayed turn. Only the host can select and say a shared line.
    GFxValue row{};
    row.type = GFxValue::kNumber;
    row.value.number = aIndex;
    const FxDelegateArgs args{{}, menu, menu->uiMovie, &row, 1};
    ENGINE_FUNCTION(click, 51509);
    click(&args);
    return {{"ok", true}, {"requested", true}};
}

Json Question(const Coop::GameInput* apInput)
{
    auto* ui = UI::Get();
    if (!ui || ui->closingAllMenus)
        return Failure("UI unavailable");
    // A different box can cover a waiting script. Report the two observations separately.
    const auto screens = apInput ? apInput->screens.load() : nullptr;
    const auto chooser = screens ? screens->WaitingFor() : std::nullopt;
    const bool open = ui->GetMenuOpen("MessageBoxMenu");
    Json result{{"ok", true}, {"open", open}, {"waiting_for", chooser ? Json(*chooser) : Json(nullptr)},
                {"text", nullptr}, {"buttons", Json::array()}};
    if (!open)
        return result;
    const auto read = [](const std::string& aPath) {
        const auto reply = MenuCommand("menu_var", {{"menu", "MessageBoxMenu"}, {"path", "_root.MessageMenu." + aPath}});
        return reply && reply->contains("value") ? reply->at("value") : Json(nullptr);
    };
    result["text"] = read("MessageText.text");
    for (uint32_t i = 0; i < Coop::kScreenButtons; ++i)
        if (read("Buttons.Button" + std::to_string(i) + "._x").is_number())
            result["buttons"].push_back(i);
    return result;
}
} // namespace

std::optional<nlohmann::json> DialogueFixture(std::string_view aCommand, const Json& aRequest)
{
    if (aCommand != "dialogue_pick" && aCommand != "question" && aCommand != "judged_line" &&
        aCommand != "info_conditions" && aCommand != "info_responses" && aCommand != "info_said")
        return {};
    if (!aRequest.is_object() || !ValidNumbers(aRequest))
        return Failure("expected unsigned form IDs and option index");
    const auto input = Coop::Runtime::ActionInput();
    if (aCommand == "question")
        return Question(input.get());

    const bool available = input ? input->CanControl() : !Coop::LocalPlay::Active() && !Coop::Runtime::OnlineBusy();
    if (aCommand == "dialogue_pick")
        return available ? Pick(aRequest.value("index", 0u), input != nullptr) : Failure("player cannot act");
    if (aCommand == "judged_line")
        return available ? Judge(aRequest, nullptr, input.get()) : Failure("dialogue unavailable");

    auto* info = Cast<TESTopicInfo>(TESForm::GetById(aRequest.value("info", 0u)));
    if (!info || info->IsDeleted() || info->IsStillLoading())
        return Failure("no such dialogue line");
    if (aCommand == "info_responses")
        return Responses(*info);
    if (aCommand == "info_conditions")
        return available ? Judge(aRequest, info, input.get()) : Failure("dialogue unavailable");

    if (aRequest.contains("said"))
    {
        if (!available)
            return Failure("player cannot act");
        if (!aRequest["said"].is_boolean())
            return Failure("expected a boolean said flag");
        const auto said = aRequest["said"].get<bool>();
        if (info->saidOnce != said)
        {
            info->saidOnce = said;
            if (const auto calls = input ? input->ActiveScripts() : nullptr)
                calls->Changed();
        }
    }
    return Json{{"ok", true}, {"said", info->saidOnce}};
}
} // namespace TestHarness
