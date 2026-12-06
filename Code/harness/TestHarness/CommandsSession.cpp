#include "TestHarness/Commands.h"
#include "TestHarness/Status.h"
#include "TestHarness/EngineCalls.h"

#include <core/World.h>
#include <game/HostService.h>
#include <core/TransportService.h>
#include <join/SteamService.h>
#include <join/JoinService.h>
#include <join/SaveService.h>
#include <core/SessionService.h>
#include <tools/BugReportService.h>
#include <Structs/SystemQuestState.h>
#include <join/IJoinBridge.h>
#include <ports/IPlayerBridge.h>

// The session: leaving, kicking, and swapping in a rebuilt plugin. Hosting and joining are driven by
// session.txt (Session.h).
namespace TestHarness
{
namespace
{
// {"cmd": "disconnect"}: leaves the session like a player quitting (join again with a new session
// request). The host is the session: when it leaves, the session ends for everyone.
nlohmann::json Disconnect(Harness&, const nlohmann::json&)
{
    auto& world = World::Get();
    if (world.IsHosting())
        world.GetHostService().StopHosting();
    else
        world.GetTransport().Close();
    return Ok();
}

// {"cmd": "kick", "player": id}: the host removes a player from the session.
nlohmann::json Kick(Harness&, const nlohmann::json& acRequest)
{
    auto& host = World::Get().GetHostService();
    if (!host.IsHosting())
        return Error("not hosting");
    host.KickPlayer(acRequest.value("player", 0u));
    return Ok();
}

// {"cmd": "difficulty", "value": 0-5}: sets the player's difficulty, as the settings menu does;
// answers with the difficulty right after (before the session's own update can change it).
nlohmann::json Difficulty(Harness&, const nlohmann::json& acRequest)
{
    EngineCalls::ChooseDifficulty(acRequest.value("value", 2u));
    return {{"ok", true}, {"difficulty", World::Get().GetPlayerBridge().GetDifficulty()}};
}

// {"cmd": "reload"}: the loader swaps in the current build next frame (Code/hotreload/Loader.cpp).
nlohmann::json Reload(Harness&, const nlohmann::json&)
{
    const HMODULE cLoader = GetModuleHandleW(L"SkyrimCoopLoader.dll");
    const auto pRequest = cLoader ? reinterpret_cast<void (*)()>(GetProcAddress(cLoader, "SkyrimCoopLoader_RequestReload")) : nullptr;
    if (!pRequest)
        return Error("not loaded by SkyrimCoopLoader");
    pRequest();
    return {{"ok", true}, {"reload", ReloadStatus()}};
}

// {"cmd": "steam_host"}: makes a Steam lobby and listens, as the Host button will.
nlohmann::json SteamHost(Harness&, const nlohmann::json&)
{
    return World::Get().ctx().at<SteamService>().Host() ? Ok() : Error("Steam not ready, or a session under way");
}

// {"cmd": "steam_invite", "friend": "<SteamID64>"}: the host invites a friend to its lobby, as the overlay's invite does.
nlohmann::json SteamInvite(Harness&, const nlohmann::json& acRequest)
{
    const uint64_t cFriend = std::stoull(acRequest.value("friend", std::string("0")));
    return World::Get().ctx().at<SteamService>().Invite(cFriend) ? Ok() : Error("not hosting a lobby, or Steam refused");
}

// {"cmd": "steam_leave"}: leaves the Steam session (the host's ends it for everyone in it).
nlohmann::json SteamLeave(Harness&, const nlohmann::json&)
{
    World::Get().ctx().at<SteamService>().Leave();
    return Ok();
}

nlohmann::json LeaveSession(Harness&, const nlohmann::json&)
{
    World::Get().GetSessionService().End();
    return Ok();
}

// {"cmd": "bug_report", "text": "..."}: a player's /bug from this game: every game writes its part of the report.
nlohmann::json BugReport(Harness&, const nlohmann::json& acRequest)
{
    World::Get().ctx().at<BugReportService>().Report(acRequest.value("text", std::string{}));
    return Ok();
}

// {"cmd": "join_world", "port": N, "choose"?: true}: joins the session on that port with the host's world, from this game
// (its character comes along) or from the main menu. With choose, the player picks its character in the join panel
// first, as a Steam invite's join does. The host across a network namespace link (SKYRIMCOOP_JOIN_HOST), loopback
// otherwise.
nlohmann::json JoinWorld(Harness&, const nlohmann::json& acRequest)
{
    const char* pHost = std::getenv("SKYRIMCOOP_JOIN_HOST");
    const std::string cEndpoint = std::format("{}:{}", pHost && *pHost ? pHost : "127.0.0.1", acRequest.value("port", 0u));
    return World::Get().ctx().at<JoinService>().Join(cEndpoint, acRequest.value("choose", false)) ? Ok()
                                                                                                    : Error("joining already, or in a session");
}

nlohmann::json Describe(const PlayerRecord& acRecord)
{
    nlohmann::json ingredients = nlohmann::json::object(), enchantments = nlohmann::json::array();
    for (const auto& cIngredient : acRecord.Knowledge.Ingredients)
        ingredients[std::format("{:X}:{:X}", cIngredient.Id.ModId, cIngredient.Id.BaseId)] = cIngredient.Effects;
    for (const auto& cEnchantment : acRecord.Knowledge.Enchantments)
        enchantments.push_back(std::format("{:X}:{:X}", cEnchantment.ModId, cEnchantment.BaseId));
    nlohmann::json perks = nlohmann::json::array(), spells = nlohmann::json::array(), skills = nlohmann::json::array();
    for (const auto& cPerk : acRecord.Perks)
        perks.push_back(std::format("{:X}:{:X}", cPerk.Id.ModId, cPerk.Id.BaseId));
    for (const auto& cSpell : acRecord.Spells)
        spells.push_back(std::format("{:X}:{:X}", cSpell.ModId, cSpell.BaseId));
    nlohmann::json words = nlohmann::json::array();
    for (const auto& cWord : acRecord.Words)
        words.push_back(std::format("{:X}:{:X}", cWord.ModId, cWord.BaseId));
    for (const auto& cSkill : acRecord.Skills)
        skills.push_back(cSkill.Level);
    nlohmann::json values = nlohmann::json::object();
    for (const auto& cValue : acRecord.Values)
        values[std::to_string(cValue.Index)] = cValue.Base;
    nlohmann::json permanent = nlohmann::json::object();
    for (const auto& cValue : acRecord.PermanentValues)
        permanent[std::to_string(cValue.Index)] = cValue.Base;
    nlohmann::json tints = nlohmann::json::array();
    for (const auto& cTint : acRecord.FaceTints.Entries)
        tints.push_back({{"name", cTint.Name}, {"type", cTint.Type}, {"color", cTint.Color}, {"alpha", cTint.Alpha}});
    nlohmann::json items = nlohmann::json::object();
    for (const auto& cItem : acRecord.Items.Entries)
    {
        const std::string cId = std::format("{:X}:{:X}", cItem.BaseId.ModId, cItem.BaseId.BaseId);
        items[cId] = items.value(cId, 0) + cItem.Count;
    }
    // Its own system quests' instances (docs/design/system-quests.md): numbers, bools and the registrations' natives.
    nlohmann::json systemQuests = nlohmann::json::object();
    if (const auto cExtra = acRecord.Extras.find(SystemQuestState::kExtra); cExtra != acRecord.Extras.end())
        if (const auto cState = SystemQuestState::Decode(cExtra->second))
            for (const auto& cQuest : cState->Quests)
            {
                nlohmann::json variables = nlohmann::json::object();
                for (const auto& cVariable : cQuest.Variables)
                    std::visit(
                        [&]<class T>(const T& acValue) {
                            if constexpr (std::is_same_v<T, int32_t> || std::is_same_v<T, float> || std::is_same_v<T, bool>)
                                variables[cVariable.Name] = acValue;
                        },
                        cVariable.Value);
                nlohmann::json timers = nlohmann::json::array();
                for (const auto& cTimer : cQuest.Timers)
                    timers.push_back(cTimer.Native);
                systemQuests[std::format("{:X}:{:X}", cQuest.Id.ModId, cQuest.Id.BaseId)] = {{"variables", variables}, {"timers", timers}};
            }
    // What its save keeps of it beside the character (player-save-state.md): the globals by their sizes.
    const auto cId = [](const GameId& acId) { return std::format("{:X}:{:X}", acId.ModId, acId.BaseId); };
    nlohmann::json favoriteItems = nlohmann::json::array(), globals = nlohmann::json::object();
    for (const auto& cItem : acRecord.Own.FavoriteItems)
        favoriteItems.push_back({{"item", cId(cItem.Stack.BaseId)}, {"hotkey", cItem.Hotkey}});
    for (const auto& [cType, cData] : acRecord.Own.Globals)
        globals[std::to_string(cType)] = cData.size();
    std::vector<std::string> effectSpells, cooldownSpells;
    for (const auto& cEffect : acRecord.Own.Effects)
        effectSpells.push_back(cId(cEffect.Spell));
    for (const auto& cCooldown : acRecord.Own.Cooldowns)
        cooldownSpells.push_back(cId(cCooldown.Spell));
    std::ranges::sort(effectSpells);
    effectSpells.erase(std::unique(effectSpells.begin(), effectSpells.end()), effectSpells.end());
    std::ranges::sort(cooldownSpells);
    const nlohmann::json own = {{"present", acRecord.Own.Present}, {"favorite_items", favoriteItems}, {"globals", globals},
                                {"damage", acRecord.Own.Damage}, {"effect_spells", effectSpells}, {"cooldown_spells", cooldownSpells},
                                {"trainings", acRecord.Own.Trainings}, {"first_person", acRecord.Own.FirstPerson}};
    // Its player-made potions' recipes, by their session ids (crafted-potions.md).
    nlohmann::json recipes = nlohmann::json::array();
    for (const Recipe& cRecipe : acRecord.Recipes)
        recipes.push_back(cRecipe.Id().BaseId);
    return {{"key", std::format("{:016x}", acRecord.CharacterId)}, {"account", acRecord.Account}, {"last_world", acRecord.LastWorld},
            {"name", acRecord.Name}, {"level", acRecord.Level}, {"base_bytes", acRecord.Base.size()},
            {"perk_points", acRecord.PerkPoints}, {"perks", perks}, {"spells", spells}, {"skills", skills}, {"values", values},
            {"permanent_values", permanent}, {"items", items}, {"tints", tints}, {"weight", acRecord.Weight}, {"words", words},
            {"ingredient_effects", ingredients}, {"enchantments", enchantments}, {"knowledge_present", acRecord.Knowledge.Present},
            {"system_quests", systemQuests}, {"recipes", recipes}, {"own", own},
            // The spells its hands hold and its voice selects (Actor::GetMagicEquipment), equipped again on applying it.
            {"magic", {{"left", cId(acRecord.Items.CurrentMagicEquipment.LeftHandSpell)},
                       {"right", cId(acRecord.Items.CurrentMagicEquipment.RightHandSpell)},
                       {"shout", cId(acRecord.Items.CurrentMagicEquipment.Shout)}}},
            // Where a kept character arrives (JoinBridge::ApplyPlayer; none: the save's player spot).
            {"cell", std::format("{:X}:{:X}", acRecord.Cell.ModId, acRecord.Cell.BaseId)},
            {"worldspace", std::format("{:X}:{:X}", acRecord.WorldSpace.ModId, acRecord.WorldSpace.BaseId)},
            {"position", acRecord.Position}};
}

// {"cmd": "player_record"}: this game's player's character as the join flow reads it (IJoinBridge::ReadPlayer), its
// account and its id ("key").
nlohmann::json PlayerRecordOf(Harness&, const nlohmann::json&)
{
    auto& world = World::Get();
    PlayerRecord record = world.ctx().at<IJoinBridge&>().ReadPlayer();
    record.Knowledge = world.ctx().at<IJoinBridge&>().ReadKnowledge();
    record.Account = world.ctx().at<JoinService>().PlayerKey();
    record.CharacterId = world.ctx().at<JoinService>().CharacterId();
    return {{"ok", true}, {"record", Describe(record)}};
}

// {"cmd": "records"}: the characters this game's loaded save keeps (and, on a host, its guests' since).
nlohmann::json Records(Harness&, const nlohmann::json&)
{
    nlohmann::json records = nlohmann::json::array();
    for (const auto& [cKey, cRecord] : World::Get().ctx().at<SaveService>().GetRecords().All())
        records.push_back(Describe(cRecord));
    return {{"ok", true}, {"records", records}};
}

// {"cmd": "forget_record", "key": "<id hex>" | "account": "..."[, "here": true]}: the game's save no longer keeps that
// character (or any of the account's); with "here", neither does this machine, that character's file or all of them
// (CharacterRecords, IJoinBridge).
nlohmann::json ForgetRecord(Harness&, const nlohmann::json& acRequest)
{
    auto& records = World::Get().ctx().at<SaveService>().GetRecords();
    const uint64_t cId = std::strtoull(acRequest.value("key", std::string()).c_str(), nullptr, 16);
    const std::string cAccount = acRequest.value("account", std::string());
    std::vector<uint64_t> forgotten;
    for (const auto& [cKept, cRecord] : records.All())
        if (cKept == cId || (!cAccount.empty() && cRecord.Account == cAccount))
            forgotten.push_back(cKept);
    for (const uint64_t cKept : forgotten)
        records.Remove(cKept);
    if (acRequest.value("here", false))
        EngineCalls::ForgetCharactersHere(cId);
    return Ok();
}

// {"cmd": "set_character"[, "id": n[, "modded": b]]}: the engine's current character, set first (with "id", this game's
// modded flag, as loading that character's own save sets it; with "modded" too, exactly that pair); its id and flag.
nlohmann::json SetCharacter(Harness&, const nlohmann::json& acRequest)
{
    auto& bridge = World::Get().ctx().at<IJoinBridge&>();
    if (acRequest.contains("id") && acRequest.contains("modded"))
        EngineCalls::RestoreCharacter(acRequest.value("id", 0u), acRequest.value("modded", false));
    else if (acRequest.contains("id"))
        bridge.SetCharacter(acRequest.value("id", 0u));
    return {{"ok", true}, {"character", bridge.CurrentCharacter()}, {"modded", EngineCalls::CurrentCharacterModded()}};
}

// {"cmd": "scan_saves"}: the main menu's scan of every save (EngineCalls::ScanAllSaves), under the main menu's list
// limit (SaveList::kAll) and the game's own again after; the characters of the saves it listed.
nlohmann::json ScanSaves(Harness&, const nlohmann::json&)
{
    auto& world = World::Get();
    auto& bridge = world.ctx().at<IJoinBridge&>();
    bridge.LimitSaveList(SaveList::Limit::kAll);
    const auto cCharacters = EngineCalls::ScanAllSaves();
    bridge.LimitSaveList(SaveList::For(bridge.IsAtMainMenu(), world.GetTransport().IsConnected() && !world.IsHosting()));
    return {{"ok", true}, {"characters", cCharacters}};
}

constexpr Command cCommands[] = {
    {"forget_record", false, &ForgetRecord},
    {"set_character", false, &SetCharacter},
    {"scan_saves", false, &ScanSaves},
    {"join_world", false, &JoinWorld},
    {"player_record", false, &PlayerRecordOf},
    {"records", false, &Records},
    {"steam_host", false, &SteamHost},
    {"steam_leave", false, &SteamLeave},
    {"leave_session", false, &LeaveSession},
    {"bug_report", false, &BugReport},
    {"steam_invite", false, &SteamInvite},
    {"disconnect", false, &Disconnect},
    {"kick", false, &Kick},
    {"difficulty", false, &Difficulty},
    {"reload", false, &Reload},
};
} // namespace

std::span<const Command> SessionCommands()
{
    return cCommands;
}
} // namespace TestHarness
