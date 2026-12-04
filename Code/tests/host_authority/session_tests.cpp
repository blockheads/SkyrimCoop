// HostSession: who gets into the session (docs/design/join-flow.md).
#include "session.h"

#include <Messages/AuthenticationResponse.h>
#include <core/JoinRefusal.h>
#include <Messages/NotifyPlayerLeft.h>
#include <Messages/DeathMessages.h>
#include <Messages/EnterCellRequest.h>
#include <Structs/LoadOrder.h>

#include <map>
#include <tuple>

namespace
{
constexpr ConnectionId_t kNewcomer = 4;

AuthenticationRequest Join(const char* acpName)
{
    return JoinRequest(acpName);
}

Mods Plugins(std::initializer_list<std::pair<const char*, bool>> aPlugins)
{
    Mods plugins;
    for (const auto& [cpName, cLight] : aPlugins)
        plugins.ModList.push_back({cpName, 0, cLight});
    return plugins;
}

JoinRefusal::Install Ours(Mods aPlugins = HostPlugins())
{
    return {"v1.0.0-0-gdeadbeef", kHostGame, std::move(aPlugins)};
}

// The system lines the host's chat got.
std::vector<std::string> HostsChat(const Session& acSession)
{
    std::vector<std::string> lines;
    for (const auto* cpLine : acSession.SentTo<NotifyChatMessageBroadcast>(kHost))
        if (cpLine->MessageType == kSystemMessage)
            lines.push_back(cpLine->ChatMessage.c_str());
    return lines;
}

// Whether the session counts aGame as a player: only a player's chat goes out.
bool IsPlayer(Session& aSession, ConnectionId_t aGame)
{
    const size_t cSent = aSession.Outbox.size();
    SendChatMessageRequest line;
    line.ChatMessage = "hello";
    aSession.Receive(aGame, line);
    const bool cIsPlayer = aSession.Outbox.size() > cSent;
    aSession.Outbox.resize(cSent);
    return cIsPlayer;
}

const AuthenticationResponse& OnlyResponse(const Session& acSession, ConnectionId_t aTo)
{
    const auto cResponses = acSession.SentTo<AuthenticationResponse>(aTo);
    REQUIRE(cResponses.size() == 1);
    return *cResponses[0];
}
} // namespace

TEST_CASE("Join: accepted with a player id and the host's difficulty", "[HostAuthority][Session]")
{
    Session session;
    session.Receive(kNewcomer, Join("Serana"));

    const auto& cResponse = OnlyResponse(session, kNewcomer);
    CHECK(cResponse.Type == AuthenticationResponse::ResponseType::kAccepted);
    CHECK(cResponse.Version == BuildCommit());
    // A new id in the player list.
    CHECK(cResponse.PlayerId != 0);
    for (const auto cPlayer : {kHost, kPeer, kOtherPeer})
        CHECK(cResponse.PlayerId != session.PlayerId(cPlayer));
    CHECK(IsPlayer(session, kNewcomer));

    CHECK(cResponse.Difficulty == 3); // the host's

    // Its plugins are the host's, so a form's id is the same in both games: no list comes back to map them.
    CHECK(cResponse.UserMods.ModList.empty());

    // The others learn the newcomer.
    CHECK(session.SentTo<NotifyPlayerJoined>(kHost).size() == 1);
    CHECK(HostsChat(session).empty());
}

TEST_CASE("Join: a game on another build is refused, told the host's build, and is not a player", "[HostAuthority][Session]")
{
    Session session;
    auto join = Join("Serana");
    join.Version = "v1.0.0-0-gdeadbeef";
    session.Receive(kNewcomer, join);

    const auto& cResponse = OnlyResponse(session, kNewcomer);
    CHECK(cResponse.Type == AuthenticationResponse::ResponseType::kWrongVersion);
    CHECK(cResponse.Version == BuildCommit());
    CHECK_FALSE(IsPlayer(session, kNewcomer));
    CHECK(session.SentTo<NotifyPlayerJoined>(kHost).empty());

    // The host's chat says who could not join and why; nobody else hears of it.
    CHECK(HostsChat(session) == std::vector<std::string>{std::format("Serana couldn't join: they run SkyrimCoop v1.0.0-0-gdeadbeef, you run {}.", BuildCommit())});
    CHECK(session.SentTo<NotifyChatMessageBroadcast>(kPeer).empty());
}

TEST_CASE("Join: a game on another Skyrim or SKSE version is refused and told the host's", "[HostAuthority][Session]")
{
    auto join = Join("Serana");
    SECTION("Skyrim") { join.Game.Runtime = GameVersions::Pack(1, 6, 640); }
    SECTION("SKSE") { join.Game.Skse = GameVersions::Pack(2, 2, 3); }

    Session session;
    session.Receive(kNewcomer, join);
    const auto& cResponse = OnlyResponse(session, kNewcomer);
    CHECK(cResponse.Type == AuthenticationResponse::ResponseType::kWrongGame);
    CHECK(cResponse.Game == kHostGame);
    CHECK_FALSE(IsPlayer(session, kNewcomer));
    REQUIRE(HostsChat(session).size() == 1);
    CHECK(HostsChat(session)[0].starts_with("Serana couldn't join: they run Skyrim 1.6."));
}

TEST_CASE("Join: the build is checked before the game", "[HostAuthority][Session]")
{
    Session session;
    auto join = Join("Serana");
    join.Version = "v1.0.0-0-gdeadbeef";
    join.Game = {};
    session.Receive(kNewcomer, join);
    CHECK(OnlyResponse(session, kNewcomer).Type == AuthenticationResponse::ResponseType::kWrongVersion);
}

TEST_CASE("Join: a game with other plugins is refused and sent the host's", "[HostAuthority][Session]")
{
    Session session;
    auto join = Join("Serana");
    join.UserMods.ModList.push_back({"SkyUI_SE.esp", 3});
    session.Receive(kNewcomer, join);

    const auto& cResponse = OnlyResponse(session, kNewcomer);
    CHECK(cResponse.Type == AuthenticationResponse::ResponseType::kModsMismatch);
    CHECK(cResponse.UserMods == HostPlugins());
    CHECK_FALSE(IsPlayer(session, kNewcomer));
    CHECK(HostsChat(session) == std::vector<std::string>{"Serana couldn't join: their plugins differ from yours (1 difference)."});
}

TEST_CASE("Load order: what differs between the host's plugins and a player's", "[HostAuthority][Session]")
{
    using enum LoadOrderDifference::Kind;
    const auto cHost = Plugins({{"Skyrim.esm", false}, {"Update.esm", false}, {"A.esp", false}, {"B.esp", false}, {"Fish.esm", true}});

    SECTION("the same plugins in the same order, whatever the case of their names")
    {
        CHECK(CompareLoadOrders(cHost, Plugins({{"skyrim.esm", false}, {"UPDATE.ESM", false}, {"A.esp", false}, {"B.esp", false}, {"fish.esm", true}})).empty());
    }
    SECTION("missing and extra")
    {
        const auto cDifferences = CompareLoadOrders(cHost, Plugins({{"Skyrim.esm", false}, {"Update.esm", false}, {"A.esp", false}, {"C.esp", false}, {"Fish.esm", true}}));
        CHECK(cDifferences == std::vector<LoadOrderDifference>{{kMissing, "B.esp"}, {kExtra, "C.esp"}});
    }
    SECTION("a light plugin loaded as a full one")
    {
        const auto cDifferences = CompareLoadOrders(cHost, Plugins({{"Skyrim.esm", false}, {"Update.esm", false}, {"A.esp", false}, {"B.esp", false}, {"Fish.esm", false}}));
        CHECK(cDifferences == std::vector<LoadOrderDifference>{{kLight, "Fish.esm", {}, {}, true}});
    }
    SECTION("the first place the order parts, once")
    {
        const auto cDifferences = CompareLoadOrders(cHost, Plugins({{"Skyrim.esm", false}, {"Update.esm", false}, {"B.esp", false}, {"A.esp", false}, {"Fish.esm", true}}));
        CHECK(cDifferences == std::vector<LoadOrderDifference>{{kOrder, "A.esp", "B.esp", "Update.esm"}});
    }
}

TEST_CASE("Join: no party limit of ours: a twelfth player gets in", "[HostAuthority][Session]")
{
    Session session;
    // Three are in; eight more, past the old limits (4 on Steam, 8 here).
    for (ConnectionId_t cConnection = 10; cConnection < 18; ++cConnection)
        session.Join(cConnection, Join("Guard"));
    session.Outbox.clear();

    session.Receive(kNewcomer, Join("Serana"));
    CHECK(OnlyResponse(session, kNewcomer).Type == AuthenticationResponse::ResponseType::kAccepted);
    CHECK(IsPlayer(session, kNewcomer));
}

TEST_CASE("Join: a player cannot join again", "[HostAuthority][Session]")
{
    Session session;
    session.Receive(kPeer, Join("Lydia"));
    CHECK(session.Outbox.empty());
}

TEST_CASE("Join: a game that is not a player can only ask to join", "[HostAuthority][Session]")
{
    Session session;
    SendChatMessageRequest chat;
    chat.ChatMessage = "hello?";
    session.Receive(kNewcomer, chat);
    CHECK(session.Outbox.empty());
}

TEST_CASE("Join: a refused game's status has the reason's code and words", "[HostAuthority][Session]")
{
    using enum AuthenticationResponse::ResponseType;
    AuthenticationResponse refusal;
    refusal.Version = "v1.0.0-3-gcafe";

    refusal.Type = kWrongVersion;
    auto status = JoinRefusal::ForPlayer(refusal, Ours());
    CHECK(status.Current == JoinStatus::State::kRefused);
    CHECK(status.Reason == "wrong_build");
    CHECK(status.Message == "The host runs SkyrimCoop v1.0.0-3-gcafe, you run v1.0.0-0-gdeadbeef. You both need the same build.");

    refusal.Type = kWrongGame;
    refusal.Game = {GameVersions::Pack(1, 6, 640), GameVersions::Pack(2, 2, 3)};
    status = JoinRefusal::ForPlayer(refusal, Ours());
    CHECK(status.Reason == "wrong_game");
    CHECK(status.Message == "The host runs Skyrim 1.6.640 with SKSE 2.2.3, you run Skyrim 1.6.1170 with SKSE 2.2.6. You both need the same versions.");

    refusal.Type = kModsMismatch;
    refusal.UserMods = Plugins({{"Skyrim.esm", false}, {"Update.esm", false}, {"USSEP.esp", false}, {"A.esp", false}, {"B.esp", false}, {"Fish.esm", true}});
    status = JoinRefusal::ForPlayer(refusal, Ours(Plugins({{"Skyrim.esm", false}, {"Update.esm", false}, {"B.esp", false}, {"A.esp", false},
                                                          {"SkyUI_SE.esp", false}, {"Fish.esm", false}})));
    CHECK(status.Reason == "mods_differ");
    CHECK(status.Message == "Your plugins differ from the host's (4 differences). You both need the same plugins in the same order.");
    CHECK(status.Details == std::vector<std::string>{"missing USSEP.esp", "light Fish.esm: the host loads it as a light plugin, you as a full one",
                                                     "extra SkyUI_SE.esp", "order: after Update.esm the host loads A.esp, you load B.esp"});

    refusal.Type = kSessionFull;
    status = JoinRefusal::ForPlayer(refusal, Ours());
    CHECK(status.Reason == "full");
    CHECK(status.Message == "The session is full.");

    // The host's line, and a game that sent no name.
    AuthenticationRequest join;
    join.Game = {GameVersions::Pack(1, 6, 640), GameVersions::Pack(2, 2, 3)};
    CHECK(JoinRefusal::ForHost(kWrongGame, join, Ours()) ==
          "A player couldn't join: they run Skyrim 1.6.640 with SKSE 2.2.3, you run Skyrim 1.6.1170 with SKSE 2.2.6.");
    CHECK(JoinRefusal::ForHost(kModsMismatch, join, Ours()) == "A player couldn't join: their plugins differ from yours (3 differences).");
}

TEST_CASE("Difficulty: the host's reaches the others when it changes", "[HostAuthority][Session]")
{
    Session session;
    session.Frame(1);
    CHECK(session.SentTo<NotifySettingsChange>(kPeer).empty()); // the joined have it already

    session.ChooseDifficulty(5);
    for (const auto cPeer : {kPeer, kOtherPeer})
    {
        const auto cNotifies = session.SentTo<NotifySettingsChange>(cPeer);
        REQUIRE(cNotifies.size() == 1);
        CHECK(cNotifies[0]->Difficulty == 5);
    }
    CHECK(session.SentTo<NotifySettingsChange>(kHost).empty()); // its own

    // Joining later: the difficulty as it is now; nothing new while it stays.
    session.Outbox.clear();
    session.Frame(3);
    CHECK(session.SentTo<NotifySettingsChange>(kPeer).empty());
    session.Receive(4, JoinRequest("Serana"));
    const auto cResponses = session.SentTo<AuthenticationResponse>(4);
    REQUIRE(cResponses.size() == 1);
    CHECK(cResponses[0]->Difficulty == 5);
}

TEST_CASE("Player list: a newcomer learns everyone here, with the host marked, and they learn it", "[HostAuthority][Session]")
{
    Session session;
    const uint32_t cNewcomerId = session.Join(kNewcomer, Join("Serana"));

    // The newcomer: one each for the three already here.
    std::map<std::string, std::tuple<uint32_t, uint16_t, bool>> known;
    for (const auto* cpJoined : session.SentTo<NotifyPlayerJoined>(kNewcomer))
    {
        known[cpJoined->Username.c_str()] = {cpJoined->PlayerId, cpJoined->Level, cpJoined->IsHost};
        CHECK_FALSE(cpJoined->Arrived); // already here: no "joined" line for them
    }
    CHECK(known.size() == 3);
    CHECK(known["Dovahkiin"] == std::tuple<uint32_t, uint16_t, bool>{session.PlayerId(kHost), 20, true});
    CHECK(known["Lydia"] == std::tuple<uint32_t, uint16_t, bool>{session.PlayerId(kPeer), 12, false});
    CHECK(known["Aela"] == std::tuple<uint32_t, uint16_t, bool>{session.PlayerId(kOtherPeer), 8, false});

    // Everyone else: the newcomer, not the host.
    for (const auto cPlayer : {kHost, kPeer, kOtherPeer})
    {
        const auto cAnnounced = session.SentTo<NotifyPlayerJoined>(cPlayer);
        REQUIRE(cAnnounced.size() == 1);
        CHECK(cAnnounced[0]->PlayerId == cNewcomerId);
        CHECK(cAnnounced[0]->Username == "Serana");
        CHECK(cAnnounced[0]->Level == 5);
        CHECK_FALSE(cAnnounced[0]->IsHost);
        CHECK(cAnnounced[0]->Arrived);
    }
}

TEST_CASE("A player going down reaches every game, its own too, with its name", "[HostAuthority][Session]")
{
    Session session;
    PlayerDeathRequest down;
    down.SessionId = session.Character(kPeer);
    down.Generation = 1;
    down.Down = true;
    session.Receive(kPeer, down);
    for (const auto cPlayer : {kHost, kPeer, kOtherPeer})
    {
        const auto cPerished = session.SentTo<NotifyPlayerPerished>(cPlayer);
        REQUIRE(cPerished.size() == 1);
        CHECK(cPerished[0]->PlayerId == session.PlayerId(kPeer));
        CHECK(cPerished[0]->Username == "Lydia");
    }
}

TEST_CASE("An older AI state part does not end the fight that holds a downed player's recovery", "[HostAuthority][records][death]")
{
    Session session;
    const uint32_t cStanding = session.Character(kOtherPeer);
    const uint32_t cNpc = session.Character(kHost);
    PlayerDeathRequest down;
    down.SessionId = session.Character(kPeer);
    down.Generation = 1;
    down.Down = true;
    session.Receive(kPeer, down);

    const auto cPart = [&](uint32_t aVersion, bool aFighting) {
        ActorAiState ai;
        ai.Combat = aFighting;
        ai.CombatTarget.SessionId = aFighting ? cStanding : 0;
        RecordRequest part;
        part.Id = cNpc;
        part.Part = {RecordKind::kAiState, aVersion, ToPartBytes(ai)};
        return part;
    };
    const auto cCombat = [&] {
        const auto cParty = session.SentTo<NotifyPartyDeath>(kPeer);
        REQUIRE(!cParty.empty());
        return cParty.back()->Combat;
    };
    session.Receive(kHost, cPart(2, true));
    CHECK(cCombat());
    session.Receive(kHost, cPart(1, false)); // late
    session.Receive(kHost, cPart(2, false)); // the same version again
    CHECK(cCombat());
    session.Receive(kHost, cPart(3, false));
    CHECK_FALSE(cCombat());
}

TEST_CASE("A host NPC removed mid-fight (disabled, a summon expired) no longer holds a downed player's recovery",
          "[HostAuthority][records][death]")
{
    Session session;
    const uint32_t cStanding = session.Character(kOtherPeer);
    const uint32_t cNpc = session.Character(kHost);
    PlayerDeathRequest down;
    down.SessionId = session.Character(kPeer);
    down.Generation = 1;
    down.Down = true;
    session.Receive(kPeer, down);

    ActorAiState ai;
    ai.Combat = true;
    ai.CombatTarget.SessionId = cStanding;
    RecordRequest part;
    part.Id = cNpc;
    part.Part = {RecordKind::kAiState, 1, ToPartBytes(ai)};
    session.Receive(kHost, part);
    const auto cCombat = [&] {
        const auto cParty = session.SentTo<NotifyPartyDeath>(kPeer);
        REQUIRE(!cParty.empty());
        return cParty.back()->Combat;
    };
    // The standing players say they stand: the timer waits only for the fight.
    for (const auto cPlayer : {kHost, kOtherPeer})
    {
        PlayerDeathRequest up;
        up.SessionId = cPlayer == kHost ? session.CharacterId(kHost) : cStanding;
        session.Receive(cPlayer, up);
    }
    REQUIRE(cCombat());
    session.Frame(1000);
    session.Frame(12000);
    CHECK(session.SentTo<NotifyPlayerRespawn>(kPeer).empty());

    // Its actor goes while it fights: no AI state saying it stopped ever comes.
    RequestRemoveCharacter removal;
    removal.SessionId = cNpc;
    session.Receive(kHost, removal);
    CHECK_FALSE(cCombat());
    CHECK(session.SentTo<NotifyPartyDeath>(kPeer).back()->RemainingMs > 0);
    session.Frame(23000);
    CHECK(session.SentTo<NotifyPlayerRespawn>(kPeer).size() == 1);
}

TEST_CASE("A downed player respawns onto the standing player's own spot", "[HostAuthority][death]")
{
    Session session;
    const uint32_t cStanding = session.Character(kOtherPeer);
    EnterCellRequest arrival;
    arrival.Tick = 1000;
    arrival.CellId = GameId{0, 0x9C5E1};
    arrival.Position = glm::vec3(10.f, 20.f, 30.f);
    arrival.How = EnterCellRequest::Travel::kBeforeJoining;
    session.Receive(kOtherPeer, arrival);
    PlayerDeathRequest up;
    up.SessionId = cStanding;
    session.Receive(kOtherPeer, up);
    PlayerDeathRequest down;
    down.SessionId = session.Character(kPeer);
    down.Generation = 1;
    down.Down = true;
    session.Receive(kPeer, down);
    session.Frame(1000);
    session.Frame(12000);
    const auto cRespawns = session.SentTo<NotifyPlayerRespawn>(kPeer);
    REQUIRE(cRespawns.size() == 1);
    // A floor the anchor stands on: the player's game finds its own beside it once there (DeathService).
    CHECK(glm::vec3(cRespawns[0]->Position) == arrival.Position);
    CHECK(cRespawns[0]->AnchorId == cStanding);
    CHECK(cRespawns[0]->Slot == 0);
}

TEST_CASE("A player killed by another player: every game's chat names the killer; an NPC's kill names no one",
          "[HostAuthority][Session]")
{
    Session session;
    const uint32_t cKiller = session.Character(kOtherPeer);
    PlayerDeathRequest down;
    down.SessionId = session.Character(kPeer);
    down.Generation = 1;
    down.Down = true;
    down.KillerId = cKiller;
    session.Receive(kPeer, down);
    for (const auto cPlayer : {kHost, kPeer, kOtherPeer})
    {
        const auto cPerished = session.SentTo<NotifyPlayerPerished>(cPlayer);
        REQUIRE(cPerished.size() == 1);
        CHECK(cPerished[0]->Username == "Lydia");
        CHECK(cPerished[0]->KillerName == "Aela");
    }

    session.Outbox.clear();
    down.Generation = 2;
    down.KillerId = session.Character(kHost); // the host's NPC
    session.Receive(kPeer, down);
    const auto cByNpc = session.SentTo<NotifyPlayerPerished>(kHost);
    REQUIRE(cByNpc.size() == 1);
    CHECK(cByNpc[0]->KillerName.empty());
}

TEST_CASE("Player list: the others drop a player who leaves; a refused game was never in it", "[HostAuthority][Session]")
{
    Session session;
    const uint32_t cPeerId = session.PlayerId(kPeer);
    session.Leave(kPeer);
    for (const auto cPlayer : {kHost, kOtherPeer})
    {
        const auto cLeft = session.SentTo<NotifyPlayerLeft>(cPlayer);
        REQUIRE(cLeft.size() == 1);
        CHECK(cLeft[0]->PlayerId == cPeerId);
        CHECK(cLeft[0]->Username == "Lydia");
    }
    CHECK(session.SentTo<NotifyPlayerLeft>(kPeer).empty());

    session.Outbox.clear();
    auto join = Join("Intruder");
    join.Version = "v1.0.0-0-gdeadbeef";
    session.Receive(kNewcomer, join);
    session.Leave(kNewcomer);
    CHECK(session.SentTo<NotifyPlayerLeft>(kHost).empty());
}

TEST_CASE("Player list: a player who leaves and joins again gets a new id", "[HostAuthority][Session]")
{
    Session session;
    const uint32_t cFirst = session.PlayerId(kPeer);
    session.Leave(kPeer);
    session.Outbox.clear();
    const uint32_t cAgain = session.Join(kPeer, Join("Lydia"));
    CHECK(cAgain != cFirst);
    for (const auto cPlayer : {kHost, kOtherPeer})
        CHECK(cAgain != session.PlayerId(cPlayer));
    // The others learn it under its new id.
    const auto cAnnounced = session.SentTo<NotifyPlayerJoined>(kHost);
    REQUIRE(cAnnounced.size() == 1);
    CHECK(cAnnounced[0]->PlayerId == cAgain);
}

