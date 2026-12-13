#include <Forms/TESForm.h>
#include <Functions/SaveLoad.h>
#include <Interface/UI.h>
#include <Play/Runtime.h>
#include <Play/SaveGate.h>
#include <Play/Storage.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <RmlUi/Core.h>
#include <SaveLoad.h>
#include <SaveLoadManager.h>
#include <TestHarness/Play/DiagnosticProbe.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/SessionProbe.h>
#include <Values/Tints.h>
#include <adapters/Actors/Appearance.h>
#include <adapters/Actors/FacePaint.h>
#include <adapters/Actors/Reference.h>
#include <atomic>
#include <chrono>
#include <copy/CopyTypes.h>
#include <cstdint>
#include <format>
#include <game/NetworkGame.h>
#include <join/SteamRoom.h>
#include <join/rules/Friends.h>
#include <join/rules/JoinPanel.h>
#include <memory>
#include <utility>
#include <vector>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

Json Failure(std::string_view aReason)
{
    return {{"ok", false}, {"error", aReason}};
}

Json ScanSaves(BGSSaveLoadManager& aManager)
{
    // Continue's all-character scan also populates the map used by Journal > Load > T.
    // Do not rebuild a list belonging to an open menu or an in-flight save.
    const auto* ui = UI::Get();
    if (!ui || ui->GetMenuOpen("Journal Menu"))
        return Failure("close the Journal before scanning saves");
    if (!Coop::Runtime::Saves().Idle())
        return {{"ok", true}, {"pending", true}};
    ENGINE_FUNCTION(populate, 35760);
    populate(&aManager);
    auto characters = Json::array();
    for (uint32_t i = 0; i < aManager.saveGameList.length; ++i)
        if (const auto* entry = aManager.saveGameList[i])
            characters.push_back(entry->characterId);
    return {{"ok", true}, {"characters", std::move(characters)}};
}

// The socket, the online visit and the renderer can each be on a different frame.
// A new request must never receive the lobby or chat from the previous visit.
std::weak_ptr<const Coop::CopyView> s_onlineActors;
uint64_t s_request{}, s_friend{};
Json s_steam;
std::atomic<uint64_t> s_layoutRequest{};
std::atomic<std::shared_ptr<const Json>> s_layout;

Json FaceLayers(const std::vector<Tints::Entry>& aLayers)
{
    auto rows = Json::array();
    for (const auto& layer : aLayers)
        rows.push_back({{"name", layer.Name}, {"type", layer.Type}, {"color", layer.Color}, {"alpha", layer.Alpha}});
    return rows;
}

Json Face(const Json& aRequest)
{
    const auto it = aRequest.find("actor");
    if (it == aRequest.end() || !it->is_number_unsigned() || !it->get<uint64_t>() || it->get<uint64_t>() > UINT32_MAX)
        return Failure("expected a player form id");
    const auto form = it->get<uint32_t>();
    const auto* player = PlayerCharacter::Get();
    if (!Coop::Runtime::Ready() || !player || player->IsStillLoading())
        return Failure("player is not loaded");
    if (form == player->formID)
        return {{"ok", true}, {"tints", FaceLayers(Coop::Native::ReadTints(*player))}};

    const auto view = Coop::LocalPlay::Active() ? Coop::LocalPlay::ActorStatus() : s_onlineActors.lock();
    if (!view || view->world != Coop::WorldId{Coop::Runtime::Access()->world})
        return Failure("no current actor view");
    for (const auto& [id, row] : view->actors)
    {
        if (id != row.record.actor.body.actor || !row.record.player || row.record.owner == view->here ||
            !row.binding || !row.ready || row.binding->world != view->world ||
            row.binding->body != row.record.actor.body || row.binding->form != form)
            continue;
        auto* actor = Cast<Actor>(TESForm::GetById(form));
        if (!actor || actor->IsDeleted() || actor->IsStillLoading())
            break;
        const Coop::Native::Reference ref(actor->GetHandle().handle.iBits, actor, form);
        if (ref.Get())
            return {{"ok", true}, {"painted", Coop::Native::IsPainted(actor)},
                    {"tints", FaceLayers(row.record.actor.looks.tints)}};
    }
    return Failure("no loaded player copy with this binding");
}

Json Observation(bool aLayout, const Json& aRequest)
{
    const auto it = aRequest.find("request");
    if (it == aRequest.end() || !it->is_number_unsigned() || !it->get<uint64_t>())
        return Failure("expected a positive observation request");
    const auto request = it->get<uint64_t>();
    if (aLayout)
    {
        const auto layout = s_layout.load();
        if (layout && layout->at("request") == request)
            return *layout;
        s_layoutRequest.store(request);
    }
    else
    {
        if (!s_steam.is_null() && s_steam.at("request") == request)
            return s_steam;
        if (aRequest.contains("friend") && !aRequest["friend"].is_number_unsigned())
            return Failure("expected a Steam friend id");
        s_friend = aRequest.value("friend", uint64_t{});
        s_request = request;
    }
    return {{"ok", true}, {"pending", true}, {"request", request}};
}

std::string_view RoomName(Coop::RoomState aState)
{
    using enum Coop::RoomState;
    switch (aState)
    {
    case Idle:
        return "idle";
    case Creating:
        return "creating";
    case Joining:
        return "joining";
    case Connecting:
        return "connecting";
    case Hosting:
        return "hosting";
    case Connected:
        return "connected";
    case Failed:
        return "failed";
    }
    return {};
}

std::string_view Source(Coop::CharacterSourceRow aSource)
{
    using enum Coop::CharacterSourceRow;
    switch (aSource)
    {
    case Host:
        return "kept";
    case Local:
        return "mine";
    case Current:
        return "bring";
    case Created:
        return "created";
    }
    return {};
}

Json ReadPanel(const Coop::JoinPanel& aPanel)
{
    auto rows = Json::array();
    for (const auto& row : aPanel.choices)
    {
        const auto& pick = row.character;
        const auto label = pick ? pick->shown : Coop::CharacterLabel{};
        rows.push_back({{"kind", pick ? Source(pick->source) : "new"},
                        {"key", std::format("{:016x}", static_cast<uint64_t>(label.id))},
                        {"name", label.name},
                        {"level", label.level}});
    }
    return {{"state", Coop::JoinStateName(aPanel.state)},
            {"reason", Coop::JoinReasonName(aPanel.reason)},
            {"message", aPanel.message},
            {"visible", aPanel.visible},
            {"characters", std::move(rows)}};
}

// Bound the transfer from the frame before Transfer to the first verified image.
// Includes decoding. No sockets, game objects or borrowed packet bytes are retained.
struct TransferClock
{
    using Clock = std::chrono::steady_clock;
    Clock::time_point previous, start;
    Coop::SaveKey key{};
    std::optional<double> elapsed;

    void Observe(bool aConnected, const Coop::Game* apGuest)
    {
        if (!aConnected || !apGuest)
        {
            *this = {};
            if (aConnected)
                previous = Clock::now();
            return;
        }
        const auto now = Clock::now();
        const auto& entry = apGuest->Entry();
        if (entry.key != key)
        {
            key = entry.key;
            start = {};
            elapsed.reset();
        }
        if (entry.phase == Coop::EntryPhase::Transfer && !elapsed)
        {
            if (start == Clock::time_point{})
                start = previous;
            if (start != Clock::time_point{} && apGuest->Transfer().payloadBytes)
                elapsed = std::chrono::duration<double, std::milli>(now - start).count();
        }
        previous = now;
    }
};
TransferClock s_transfer;

void ReadParty(Json& aResult, Coop::Game& aGame)
{
    const auto view = aGame.Actors().Status();
    if (!view || view->world != aGame.World())
        return;
    aResult["player_id"] = static_cast<uint32_t>(view->here);
    auto rows = Json::array();
    for (const auto& member : aGame.Tools().Roster())
    {
        Json row{{"player_id", static_cast<uint32_t>(member.player)}, {"name", member.name},
                 {"host", member.host}, {"health", member.health}};
        if (const auto guest = aGame.PlayingCharacter(member.player))
        {
            row["account"] = guest->account;
            row["key"] = std::format("{:016x}", static_cast<uint64_t>(guest->id));
        }
        rows.push_back(std::move(row));
    }
    aResult["players"] = std::move(rows);
    auto copies = Json::array();
    for (const auto& [id, actor] : view->actors)
    {
        const auto& binding = actor.binding;
        const auto& record = actor.record;
        if (id == record.actor.body.actor && record.player && record.owner != view->here && binding &&
            binding->world == view->world &&
            binding->body == record.actor.body && binding->form)
            copies.push_back({{"player_id", static_cast<uint32_t>(record.owner)}, {"form", binding->form},
                              {"ready", actor.ready}});
    }
    aResult["copies"] = std::move(copies);
}

Rml::String VisibleText(Rml::Element& aRow, const char* aSelector)
{
    const auto* text = aRow.QuerySelector(aSelector);
    return text && text->IsVisible(true) ? text->GetInnerRML() : Rml::String{};
}

void ReadChat(Json& aResult, Rml::Element& aChat)
{
    aResult["open"] = aChat.IsClassSet("open");
    aResult["draft"] = VisibleText(aChat, ".draft");
    Rml::ElementList lines;
    aChat.QuerySelectorAll(lines, ".line");
    for (auto* line : lines)
    {
        if (!line->IsVisible(true))
            continue;
        const auto text = VisibleText(*line, ".text");
        const bool system = line->IsClassSet("system");
        if (system)
            aResult["system"].push_back(text);
        aResult["lines"].push_back({{"speaker", VisibleText(*line, ".name")}, {"text", text},
                                    {"system", system}, {"perished", line->IsClassSet("perished")}});
    }
}

void ReadMembers(Json& aResult, Rml::Element& aParty)
{
    Rml::ElementList members;
    aParty.QuerySelectorAll(members, ".member");
    for (auto* member : members)
    {
        if (!member->IsVisible(true))
            continue;
        const auto name = VisibleText(*member, ".name");
        const auto* icon = member->QuerySelector(".mood");
        const auto mood = icon && icon->IsVisible(true) ? icon->GetAttribute<Rml::String>("src", "") : Rml::String{};
        // The level shares its container with the host badge and loading status.
        Rml::String level;
        Rml::ElementList labels;
        member->QuerySelectorAll(labels, ".level span");
        for (const auto* label : labels)
            if (label->IsVisible(true) && !label->IsClassSet("host") && !label->IsClassSet("status"))
                level += label->GetInnerRML();
        aResult["party"].push_back(name);
        aResult["members"].push_back({{"name", name}, {"badge", VisibleText(*member, ".host")}, {"level", level},
                                      {"mood", mood}, {"away", member->IsClassSet("away")},
                                      {"dead", member->IsClassSet("dead")}});
    }
}
} // namespace

void ObserveSteam(Coop::SteamDirectory& aSteam, const Coop::SteamRoom& aRoom, const Coop::NetworkGame& aNetwork,
                  const Coop::JoinPanel& aPanel)
{
    const auto& room = aRoom.GetStatus();
    auto* game = aNetwork.Playing();
    s_transfer.Observe(room.state == Coop::RoomState::Connected, game);
    if (aNetwork.InParty())
        s_onlineActors = game->Actors().Status();
    else
        s_onlineActors.reset();
    if (!s_request)
        return;
    Json result{{"ok", true}, {"request", std::exchange(s_request, 0)},
                {"id", aSteam.GetUserId()}, {"name", aSteam.GetPersonaName()},
                {"session", {{"state", RoomName(room.state)}, {"lobby", room.lobby},
                             {"owner", room.owner}, {"error", room.reason}}},
                {"join", ReadPanel(aPanel)}, {"in_party", aNetwork.InParty()},
                {"line", {{"connections", ConnectionRows(&aNetwork)}}}};
    // Only disclose the invited account's exact, unambiguous chat name.
    if (const auto user = std::exchange(s_friend, 0))
    {
        const auto friends = aSteam.GetFriends();
        if (friends && friends->contains(user) && Coop::FindSteamFriend(*friends, friends->at(user)) == user)
            result["friend_name"] = friends->at(user);
    }
    if (game)
    {
        result["world"] = static_cast<uint64_t>(game->World());
        if (room.state == Coop::RoomState::Connected)
        {
            const auto stats = game->Transfer();
            result["installed"] = aNetwork.InParty() && game->Loading() == Coop::LoadResult::Loaded;
            result["timings"] = {{"payload_bytes", stats.payloadBytes}, {"from_store", stats.fromStore},
                                 {"against_held", stats.againstHeld}, {"retried", stats.retried}};
            if (s_transfer.elapsed)
                result["timings"]["transfer_ms"] = *s_transfer.elapsed;
        }
        if (aNetwork.InParty())
            ReadParty(result, *game);
    }
    s_steam = std::move(result);
}

void ObserveSessionUi(Rml::Context& aContext)
{
    const auto request = s_layoutRequest.exchange(0);
    if (!request)
        return;
    Json result{{"ok", true}, {"request", request}, {"open", false}, {"draft", ""},
                {"system", Json::array()}, {"party", Json::array()},
                {"members", Json::array()}, {"lines", Json::array()}};
    for (int i = 0; i < aContext.GetNumDocuments(); ++i)
    {
        auto* document = aContext.GetDocument(i);
        if (!document)
            continue;
        if (auto* picker = document->GetElementById("characters"); picker && picker->IsVisible(true))
            if (const auto* selected = picker->QuerySelector(".character.selected"))
                result["selected"] = selected->GetId();
        if (auto* chat = document->GetElementById("chat"); chat && chat->IsVisible(true))
            ReadChat(result, *chat);
        if (auto* party = document->GetElementById("party"); party && party->IsVisible(true))
            ReadMembers(result, *party);
    }
    s_layout.store(std::make_shared<const Json>(std::move(result)));
}

std::optional<nlohmann::json> SessionProbe(std::string_view aCommand, const nlohmann::json& aRequest)
{
    if (aCommand == "session_face")
        return Face(aRequest);
    if (aCommand == "steam_status" && Coop::LocalPlay::Active())
        return Failure("leave local play before observing the Steam visit");
    if (aCommand == "steam_status" || aCommand == "session_ui")
        return Observation(aCommand == "session_ui", aRequest);
    if (aCommand != "scan_saves" && aCommand != "current_character")
        return {};
    if (aRequest.contains("id") || aRequest.contains("modded"))
        return Failure("load a save to change the current character");
    if (!Coop::Runtime::Ready() || Coop::Runtime::Access()->mode != Coop::SaveMode::Host)
        return Failure("expected a loaded host");
    auto* manager = BGSSaveLoadManager::Get();
    const auto* game = BGSSaveLoadGame::Get();
    const auto& saves = Coop::Runtime::Saves();
    if (!manager || !game || game->IsSavingOrLoading() || saves.ChangingWorld() || saves.Transferring())
        return Failure("save manager unavailable or busy");
    if (aCommand == "scan_saves")
        return ScanSaves(*manager);
    return Json{{"ok", true},
                {"character", manager->currentCharacterId},
                {"modded", manager->currentCharacterModded != 0},
                {"game_modded", BGSSaveLoadManager::IsGameModded()}};
}
} // namespace TestHarness
