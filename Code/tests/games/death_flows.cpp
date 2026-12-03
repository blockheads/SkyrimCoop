// Death and respawn across games (docs/design/copy-contract.md): a copy dies by its owner's death, never by its own
// health; a player dies on its own game and is revived there, and the others spawn its copy again.
#include "Party.h"
#include "Fixtures.h"

#include <core/SessionNoticeEvent.h>
#include <Messages/NotifyRespawn.h>
#include <Messages/NotifyPartyTravel.h>
#include <core/RemoteComponent.h>
#include <core/PlayerComponent.h>
#include <core/PlayerDeathEvent.h>
#include <death/DeathService.h>
#include <join/SaveService.h>
#include <join/JoinService.h>
#include <core/MenuEvent.h>
#include <core/PlayerLooksChangeEvent.h>

namespace
{
constexpr uint32_t kSmoke = 0x00031D2E;
constexpr uint32_t kGuard = 0x0001A67C;
constexpr glm::vec3 kSmokeMarker{500.f, 400.f, 0.f}; // QASmoke's COC marker

void Plugins(FakeEngine& aEngine)
{
    aEngine.Actors.at(FakeEngine::kPlayer).Cell = kSmoke;
    aEngine.LoadCell(kSmoke);
    aEngine.CocMarkers[kSmoke] = kSmokeMarker;
    aEngine.Player.Level = 7;
    aEngine.References[0xECA].Cell = kSmoke;
    aEngine.References[0xECA].Locked = true;
}

// aGame's chat lines about the session (SessionNoticeEvent), "red: " before the ones it shows in red.
struct ChatNotices
{
    explicit ChatNotices(World& aGame)
        : Connection(aGame.GetDispatcher().sink<SessionNoticeEvent>().connect<&ChatNotices::On>(*this))
    {
    }
    void On(const SessionNoticeEvent& acNotice) { Lines.push_back((acNotice.Perished ? "red: " : "") + acNotice.Text); }
    [[nodiscard]] bool Has(const std::string& acLine) const { return std::ranges::find(Lines, acLine) != Lines.end(); }
    std::vector<std::string> Lines;
    entt::scoped_connection Connection;
};

// aGame's copy of the other game's player, by form id (0: none).


// aGame's dead player copies.
size_t DeadPlayerCopies(const FakeEngine& acEngine)
{
    return std::ranges::count_if(acEngine.CopiesOf(), [&](uint32_t aId) { return acEngine.Actors.at(aId).Player && acEngine.Actors.at(aId).Dead; });
}
} // namespace

SCENARIO("A host NPC dies: its copy dies with it", "[death]")
{
    Party party(1, Plugins);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());

    uint32_t guard = 0;
    party.As(party.Host(), [&] { guard = host.LoadNpc(kGuard, kSmoke, {20.f, 20.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest has the host's guard");
    party.Agree("the games agree on the guard");

    WHEN("the host's player kills the guard")
    {
        const uint32_t cCopy = guest.CopiesOf(kGuard)[0];
        party.As(party.Guest(), [&] { guest.Hit(cCopy, 200.f); });
        REQUIRE(guest.GetActorValue(cCopy, FakeEngine::kHealth) <= 0.f);
        CHECK_FALSE(guest.IsActorDead(cCopy));
        party.As(party.Host(), [&] { host.Hit(guard, 200.f); });
        REQUIRE(host.IsActorDead(guard));
        party.Until([&] { return guest.GetActorValue(cCopy, FakeEngine::kHealth) <= 0.f; },
                    "the copy shows the guard's health",
                    [&] {
                        return std::format("the guard's health {}, its copy's {}",
                                           host.GetActorValue(guard, FakeEngine::kHealth),
                                           guest.GetActorValue(cCopy, FakeEngine::kHealth));
                    });
        THEN("it is not dead by its own health (deferred kill), but by the guard's death")
        {
            party.Until([&] { return guest.IsActorDead(cCopy); }, "the guest's copy dies");
            party.Agree("the games agree on the dead guard");
        }
    }
}

SCENARIO("A player joining, going down and leaving: every game's chat says so, going down in red", "[death][session]")
{
    Party party(1, Plugins, false);
    FakeEngine& guest = Party::Engine(party.Guest());
    const ChatNotices cHostChat(party.Host());
    const ChatNotices cGuestChat(party.Guest());
    party.Join(party.Guest());
    party.Until([&] { return cHostChat.Has("Lydia joined the party."); }, "the host's chat says the guest joined");
    party.Agree("the games agree on the players");
    THEN("the guest's chat names nobody joining: the host was there already")
    {
        CHECK(std::ranges::none_of(cGuestChat.Lines, [](const auto& acLine) { return acLine.ends_with("joined the party."); }));
    }

    WHEN("the guest's player takes a deadly hit")
    {
        party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
        party.Until([&] { return cHostChat.Has("red: Lydia has perished.") && cGuestChat.Has("red: Lydia has perished."); },
                    "each game's chat says, in red, that the guest's player perished");
    }

    WHEN("the guest leaves")
    {
        party.Leave(party.Guest());
        party.Until([&] { return cHostChat.Has("Lydia left the party."); }, "the host's chat says the guest left");
    }
}

namespace
{
glm::vec3 At(const FakeEngine& acEngine)
{
    const auto& p = acEngine.Actors.at(FakeEngine::kPlayer);
    return {p.Position[0], p.Position[1], p.Position[2]};
}
void Frames(Party& aParty, size_t aCount)
{
    for (size_t i = 0; i < aCount; ++i)
        aParty.Frame();
}
}

SCENARIO("A guest stays down through combat, then respawns beside the standing host", "[death]")
{
    Party party(1, Plugins);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Agree("the players are present");
    party.As(party.Host(), [&] { host.PlayerStands(kSmoke, {700.f, 800.f, 0.f}); });
    party.As(party.Guest(), [&] {
        guest.PlayerStands(kSmoke, {-300.f, 100.f, 0.f});
        guest.ForceActorValue(FakeEngine::kPlayer, 0, FakeEngine::kMagicka, 5000.f);
    });
    party.Agree("movement and the owner's 5000 magicka reach its copy");
    const auto cHostAt = At(host);
    const auto cCopy = PlayerCopy(host);
    const auto cMade = host.Actors.at(cCopy).Made;
    const auto cFallAt = At(guest);
    const auto cTravels = host.Travels;
    uint32_t guard{};
    party.As(party.Host(), [&] {
        guard = host.LoadNpc(kGuard, kSmoke, {750.f, 800.f, 0.f});
        host.Fights(guard, FakeEngine::kPlayer);
    });
    party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
    auto& death = party.Guest().ctx().at<DeathService>();
    party.Until([&] { return death.IsDown(); }, "the guest reports being down");
    party.Until([&] { return death.Spectating() != 0; }, "the guest watches the standing host");
    Frames(party, 720);
    CHECK(death.IsDown());
    CHECK(At(guest) == cFallAt);

    WHEN("combat ends, then starts again before ten seconds")
    {
        party.As(party.Host(), [&] { host.Fights(guard, 0); });
        Frames(party, 300);
        CHECK(death.IsDown());
        party.As(party.Host(), [&] { host.Fights(guard, FakeEngine::kPlayer); });
        Frames(party, 360);
        CHECK(death.IsDown());
        party.As(party.Host(), [&] { host.Fights(guard, 0); });
        Frames(party, 540);
        CHECK(death.IsDown());
        Frames(party, 120);
        party.Until([&] { return !death.IsDown(); }, "the guest respawns after ten clear seconds");
        CHECK(At(guest) != cFallAt);
        CHECK(glm::distance(At(guest), cHostAt) <= 200.f);
        CHECK(At(guest) != cHostAt);
        CHECK(At(host) == cHostAt);
        CHECK(host.Travels == cTravels);
        CHECK(death.Spectating() == 0);
        party.Until([&] {
            const auto copy = PlayerCopy(host);
            return copy && (copy != cCopy || host.Actors.at(copy).Made != cMade);
        }, "the other game shows a fresh living player rather than standing the fallen copy up");
        party.Agree("copies show the respawned player with its current values");
        CHECK(guest.GetActorValue(FakeEngine::kPlayer, FakeEngine::kMagicka) == 5000.f);
        CHECK(host.GetActorValue(PlayerCopy(host), FakeEngine::kMagicka) == 5000.f);
    }

    WHEN("the guard is disabled while it fights (a script's Disable, a summon's end)")
    {
        party.As(party.Host(), [&] { host.DisableActor(guard, false); });
        Frames(party, 540);
        CHECK(death.IsDown());
        Frames(party, 120);
        party.Until([&] { return !death.IsDown(); }, "the guest respawns ten seconds after its fighter went");
        CHECK(glm::distance(At(guest), cHostAt) <= 200.f);
    }
}

SCENARIO("Healing cannot revive a downed player early", "[death]")
{
    Party party(1, Plugins);
    auto& guest = Party::Engine(party.Guest());
    party.Agree("the players are present");
    party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
    auto& death = party.Guest().ctx().at<DeathService>();
    party.Until([&] { return death.IsDown(); }, "the guest is down");
    party.As(party.Guest(), [&] { guest.ForceActorValue(FakeEngine::kPlayer, 2, FakeEngine::kHealth, 100.f); });
    Frames(party, 300);
    CHECK(death.IsDown());
    CHECK(!guest.IsPlayerAlive());
}

SCENARIO("A player really dies: its copies die with it, it spectates once dead, and its game never reloads", "[death]")
{
    Party party(2, Plugins);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    auto& other = Party::Engine(party.Guest(1));
    party.Agree("all players are present");
    uint32_t guard{};
    party.As(party.Host(), [&] {
        guard = host.LoadNpc(kGuard, kSmoke, {750.f, 800.f, 0.f});
        host.Fights(guard, FakeEngine::kPlayer);
    });
    auto& death = party.Guest().ctx().at<DeathService>();
    party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
    party.Until([&] { return death.IsDown(); }, "the guest goes down as it dies");
    CHECK(!guest.IsPlayerAlive());
    CHECK(death.Spectating() == 0);
    party.Until([&] { return DeadPlayerCopies(host) == 1 && DeadPlayerCopies(other) == 1; },
                "the other games' copies of the guest die by its death action");
    party.Until([&] { return death.Spectating() != 0; }, "spectating starts once the guest is dead (its ragdoll at rest)");
    Frames(party, FakeEngine::kDeathReloadFrames);
    CHECK(!guest.Reloaded);

    const auto cFirst = death.Spectating();
    party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(SpectateCycleEvent{1}); });
    CHECK(death.Spectating() != cFirst);
    party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(SpectateCycleEvent{-1}); });
    CHECK(death.Spectating() == cFirst);

    WHEN("the party recovers")
    {
        party.As(party.Host(), [&] { host.Fights(guard, 0); });
        Frames(party, 660);
        party.Until([&] { return !death.IsDown(); }, "the guest respawns");
        CHECK(guest.IsPlayerAlive());
        CHECK(guest.GetActorValue(FakeEngine::kPlayer, FakeEngine::kHealth) > 0.f);
        party.Until([&] { return PlayerCopy(host) && PlayerCopy(other) && DeadPlayerCopies(host) == 0 && DeadPlayerCopies(other) == 0; },
                    "every game shows the guest alive again", [&] {
                        std::string out;
                        for (const FakeEngine* pGame : {&host, &other})
                            for (const uint32_t cId : pGame->CopiesOf())
                                if (pGame->Actors.at(cId).Player)
                                    out += std::format("{}:{:X} dead {} made {} base {:X}; ", pGame == &host ? "host" : "other", cId,
                                                       pGame->Actors.at(cId).Dead, pGame->Actors.at(cId).Made, pGame->Actors.at(cId).Base);
                        return out;
                    });
        CHECK(!guest.Reloaded);
    }

    WHEN("the guest leaves while down")
    {
        party.Leave(party.Guest());
        CHECK(!death.IsDown());
        CHECK(death.Spectating() == 0);
        THEN("its game's own death rules are back: the reload is not held")
        {
            CHECK(!guest.DeathReloadHeld);
        }
    }
}

SCENARIO("Spectating follows a standing player's replacement copy", "[death]")
{
    Party party(1, Plugins);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Agree("both players are present");
    party.As(party.Host(), [&] { host.Fights(FakeEngine::kPlayer, PlayerCopy(host)); });
    party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
    auto& death = party.Guest().ctx().at<DeathService>();
    party.Until([&] { return death.Spectating() != 0; }, "the guest watches the standing host");
    const auto old = PlayerCopy(guest);
    party.As(party.Host(), [&] { party.Host().GetDispatcher().trigger(PlayerLooksChangeEvent{}); });
    party.Until([&] { return PlayerCopy(guest) && PlayerCopy(guest) != old; }, "the host's changed looks replace its copy");
    party.Until([&] { return guest.CameraTarget == PlayerCopy(guest); }, "the camera watches the replacement copy", [&] { return std::format("target {:X} copy {:X} old {:X} spect {}", guest.CameraTarget, PlayerCopy(guest), old, death.Spectating()); });
    CHECK(death.IsDown());
}

SCENARIO("A party wipe loads nothing until the host loads the save it chooses", "[death][join]")
{
    Party party(1, Plugins);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Agree("both players are present");
    // The guest stands away from the host at the checkpoint, where the host's load brings it back.
    auto& guestPlayer = guest.Actors.at(FakeEngine::kPlayer);
    guestPlayer.Position[0] += 500.f;
    const float cGuestAt = guestPlayer.Position[0];
    party.Until([&] { return std::abs(host.Actors.at(PlayerCopy(host)).Position[0] - cGuestAt) < 1.f; },
                "the host's copy of the guest walks with it");
    const auto cSave = [&](const std::string& acName) {
        party.As(party.Host(), [&] { (void)host.SaveNow(acName); });
        party.Until([&] { return host.MadeSave.has_value(); }, "the host writes the save");
        party.As(party.Host(), [&] { REQUIRE(host.SaveNow(acName).has_value()); });
    };
    cSave("BeforeBattle");
    party.As(party.Host(), [&] { host.SetLock(0xECA, false, 0); });
    party.As(party.Guest(), [&] {
        guest.Player.Level = 22;
        party.Guest().GetDispatcher().trigger(MenuEvent{"InventoryMenu", false});
    });
    party.Until([&] { return !guest.References.at(0xECA).Locked; }, "the world changes after the checkpoint");
    // A newer save the host does not choose.
    cSave("Newer");
    const size_t cSaves = host.Saves.size();
    party.As(party.Host(), [&] { host.Hit(FakeEngine::kPlayer, 200.f); });
    party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
    auto& hostDeath = party.Host().ctx().at<DeathService>();
    auto& guestDeath = party.Guest().ctx().at<DeathService>();
    party.Until([&] { return hostDeath.Status() == DeathService::kWipedHost && guestDeath.Status() == DeathService::kWipedGuest; },
                "each game says the host chooses the save");
    Frames(party, 900);
    CHECK(host.Loaded.empty());
    CHECK(guest.Loaded.empty());
    CHECK(hostDeath.IsDown());
    CHECK(guestDeath.IsDown());
    CHECK(party.Guest().GetTransport().IsOnline());

    party.As(party.Host(), [&] { CHECK_FALSE(host.PlayerLoads("BeforeBattle")); });
    party.Until([&] { return host.Loaded.size() == 1 && guest.Loaded.size() == 1; }, "both games load the chosen save");
    party.Until([&] { return party.Host().GetTransport().IsOnline() && party.Guest().GetTransport().IsOnline() &&
                             !party.Guest().ctx().at<JoinService>().IsJoining(); },
                "the party rejoins in the restored world", {}, nullptr,
                std::chrono::seconds{static_cast<int64_t>(JoinService::kLoadSeconds)});
    CHECK(!hostDeath.IsDown());
    CHECK(!guestDeath.IsDown());
    CHECK(host.Saves.size() == cSaves);
    CHECK(guest.Player.Name == "Lydia");
    CHECK(guest.Player.Level == 7);
    CHECK(std::abs(guestPlayer.Position[0] - cGuestAt) < 1.f);
    CHECK(host.References.at(0xECA).Locked);
    CHECK(guest.References.at(0xECA).Locked);
    party.Agree("the restored players have their own copies");
}

SCENARIO("A guest joining a wiped party and dying waits for the host's load too", "[death][join]")
{
    Party party(2, Plugins, false);
    auto& host = Party::Engine(party.Host());
    auto& first = Party::Engine(party.Guest(0));
    auto& late = Party::Engine(party.Guest(1));
    party.Join(party.Guest(0));
    party.Until([&] { return PlayerCopy(host) && PlayerCopy(first); }, "the host and the first guest see each other");
    party.As(party.Host(), [&] { host.Hit(FakeEngine::kPlayer, 200.f); });
    party.As(party.Guest(0), [&] { first.Hit(FakeEngine::kPlayer, 200.f); });
    auto& hostDeath = party.Host().ctx().at<DeathService>();
    party.Until([&] { return hostDeath.Status() == DeathService::kWipedHost; }, "the party is wiped");

    party.Join(party.Guest(1));
    party.Agree("the late guest is present");
    party.As(party.Guest(1), [&] { late.Hit(FakeEngine::kPlayer, 200.f); });
    auto& lateDeath = party.Guest(1).ctx().at<DeathService>();
    party.Until([&] { return lateDeath.IsDown() && lateDeath.Status() == DeathService::kWipedGuest; },
                "the late guest goes down and waits for the host");
    Frames(party, 900);
    CHECK(lateDeath.IsDown());
    CHECK(host.Loaded.empty());
    CHECK(late.Loaded.empty());
}

SCENARIO("A standing guest's combat holds a downed host", "[death]")
{
    Party party(1, Plugins);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Agree("both players are present");
    party.As(party.Guest(), [&] { guest.Fights(FakeEngine::kPlayer, PlayerCopy(guest)); });
    party.As(party.Host(), [&] { host.Hit(FakeEngine::kPlayer, 200.f); });
    auto& death = party.Host().ctx().at<DeathService>();
    party.Until([&] { return death.Status() == "Party in combat"; }, "the host counts the standing guest's combat");
    Frames(party, 720);
    CHECK(death.IsDown());
    party.As(party.Guest(), [&] { guest.Fights(FakeEngine::kPlayer, 0); });
    Frames(party, 660);
    party.Until([&] { return !death.IsDown(); }, "the host respawns beside the guest");
    CHECK(glm::distance(At(host), At(guest)) <= 200.f);
}

SCENARIO("Respawning a downed player does not give back a cutscene's controls", "[death][cutscene]")
{
    Party party(1, Plugins);
    auto& guest = Party::Engine(party.Guest());
    party.Agree("both players are present");
    party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
    auto& death = party.Guest().ctx().at<DeathService>();
    party.Until([&] { return death.Spectating() != 0; }, "the guest watches the host");
    party.WorldScript(party.Host(), DisablePlayerControls());
    party.Until([&] { return guest.CameraTarget == FakeEngine::kPlayer; }, "the shared cutscene owns the guest's camera");
    Frames(party, 660);
    party.Until([&] { return !death.IsDown(); }, "the guest respawns during the cutscene");
    CHECK(!guest.Has(PartyRules::kMovement));
    party.WorldScript(party.Host(), EnablePlayerControls());
    party.Until([&] { return guest.Has(PartyRules::kMovement); }, "the cutscene gives movement back");
}

SCENARIO("A guest respawning beside a host at an outer wall stands on the host's side of it", "[death]")
{
    Party party(1, Plugins);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Agree("the players are present");
    // The room's floor ends at an outer wall 50 units east of the host: past it nothing, out of the map.
    guest.Floors = {{kSmoke, {-2000.f, -2000.f}, {750.f, 2000.f}, 0.f}};
    party.As(party.Host(), [&] { host.PlayerStands(kSmoke, {700.f, 800.f, 0.f}); });
    party.As(party.Guest(), [&] { guest.PlayerStands(kSmoke, {-300.f, 100.f, 0.f}); });
    party.Agree("movement reaches the copies");
    party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
    auto& death = party.Guest().ctx().at<DeathService>();
    party.Until([&] { return death.IsDown(); }, "the guest is down");
    Frames(party, 660);
    party.Until([&] { return !death.IsDown(); }, "the guest respawns after ten clear seconds");
    const auto cAt = At(guest);
    CHECK(cAt.x <= 750.f);
    CHECK(guest.FloorBelow(kSmoke, cAt.x, cAt.y, cAt.z + 10.f) == cAt.z - 5.f);
    CHECK(glm::distance(glm::vec2(cAt), glm::vec2(At(host))) >= 80.f);
    CHECK(glm::distance(cAt, At(host)) <= 200.f);
}

SCENARIO("Respawn uses the standing party's current location after travel", "[death][travel]")
{
    constexpr uint32_t inn = 0x13419;
    Party party(1, [](FakeEngine& e) { Plugins(e); e.LoadCell(inn); });
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Agree("both players are present");
    party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
    auto& death = party.Guest().ctx().at<DeathService>();
    party.Until([&] { return death.IsDown(); }, "the guest is down");
    party.As(party.Host(), [&] { host.MoveActorTo(FakeEngine::kPlayer, inn, 800.f, 900.f, 0.f); });
    party.Until([&] { return guest.GetPlayerParentCellId() == inn; }, "the downed player follows the party's travel");
    Frames(party, 660);
    party.Until([&] { return !death.IsDown(); }, "the guest respawns at the party's new location");
    CHECK(guest.GetPlayerParentCellId() == inn);
    CHECK(glm::distance(At(guest), At(host)) <= 200.f);
    CHECK(At(guest) != kSmokeMarker);
}

SCENARIO("A /tpa landing while a down player's respawn move is queued stands it up where the summon took it", "[death][travel]")
{
    constexpr uint32_t inn = 0x13419;
    Party party(1, [](FakeEngine& e) { Plugins(e); e.LoadCell(inn); });
    auto& guest = Party::Engine(party.Guest());
    party.Agree("both players are present");
    party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
    auto& death = party.Guest().ctx().at<DeathService>();
    party.Until([&] { return death.IsDown(); }, "the guest is down");
    // The summon arrives with the respawn, before its move: the engine carries out only the latest move.
    struct SummonOnRespawn
    {
        void On(const NotifyPlayerRespawn&)
        {
            NotifyPartySummon summon;
            summon.Destination.CellId = GameId(0, inn);
            summon.Destination.Position = glm::vec3(800.f, 900.f, 0.f);
            summon.Username = "Dovahkiin";
            pGame->GetDispatcher().trigger(summon);
        }
        World* pGame;
    } summonOnRespawn{&party.Guest()};
    entt::scoped_connection connection =
        party.Guest().GetDispatcher().sink<NotifyPlayerRespawn>().connect<&SummonOnRespawn::On>(summonOnRespawn);
    Frames(party, 660);
    party.Until([&] { return !death.IsDown(); }, "the guest gets up in the inn, where the summon took it",
                [&] { return std::format("guest in {:X}", guest.GetPlayerParentCellId()); });
    CHECK(guest.GetPlayerParentCellId() == inn);
    CHECK(At(guest) == glm::vec3(800.f, 900.f, 0.f)); // on the summon's spot, not placed beside it
}

SCENARIO("Rebuilding a player's copy retains its owner's latest magicka", "[death][values]")
{
    Party party(1, Plugins);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Agree("the player was announced with 100 magicka");
    party.As(party.Guest(), [&] { guest.ForceActorValue(FakeEngine::kPlayer, 0, FakeEngine::kMagicka, 5000.f); });
    party.Until([&] { return host.GetActorValue(PlayerCopy(host), FakeEngine::kMagicka) == 5000.f; },
                "the copy receives the owner's 5000 magicka");
    uint32_t session = 0;
    for (const auto e : party.Host().view<RemoteComponent, PlayerComponent>())
        session = party.Host().get<RemoteComponent>(e).Id;
    REQUIRE(session);
    const auto old = PlayerCopy(host);
    const auto made = host.Actors.at(old).Made;
    party.As(party.Host(), [&] {
        NotifyRespawn rebuild;
        rebuild.ActorId = session;
        party.Host().GetDispatcher().trigger(rebuild);
    });
    party.Until([&] { return PlayerCopy(host) && (PlayerCopy(host) != old || host.Actors.at(PlayerCopy(host)).Made != made); }, "the host builds a fresh copy");
    party.Agree("a fresh copy still has the owner's accepted values");
    CHECK(host.GetActorValue(PlayerCopy(host), FakeEngine::kMagicka) == 5000.f);
}

SCENARIO("Spectating is third person only: a view dropped into the watched player's head goes back out", "[death]")
{
    Party party(1, Plugins);
    auto& guest = Party::Engine(party.Guest());
    party.Agree("both players are present");
    auto& death = party.Guest().ctx().at<DeathService>();
    party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
    party.Until([&] { return death.Spectating() != 0; }, "the dead guest spectates the host");

    guest.FirstPerson = true; // the POV key, or a zoom all the way in
    party.Until([&] { return !guest.FirstPerson; }, "the view goes back to third person");

    WHEN("the guest stands again")
    {
        party.As(party.Host(), [] {});
        Frames(party, 660);
        party.Until([&] { return !death.IsDown(); }, "the guest respawns");
        guest.FirstPerson = true;
        Frames(party, 5);
        THEN("its own first person view is its to keep") CHECK(guest.FirstPerson);
    }
}

SCENARIO("Players can't loot each other: a dead player's body opens no loot menu, an NPC's does", "[death][items]")
{
    Party party(1, Plugins);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Agree("both players are present");
    uint32_t guard{};
    party.As(party.Host(), [&] {
        guard = host.LoadNpc(kGuard, kSmoke, {750.f, 800.f, 0.f});
        host.Fights(guard, FakeEngine::kPlayer);
    });

    WHEN("the guest dies and the host activates its body")
    {
        party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
        party.Until([&] { return DeadPlayerCopies(host) == 1; }, "the host's copy of the guest dies");
        party.As(party.Host(), [&] { host.Activates(FakeEngine::kPlayer, PlayerCopy(host)); });
        CHECK(host.LootMenuOf == 0);
    }

    WHEN("the host kills the guard and activates its body")
    {
        party.As(party.Host(), [&] {
            host.Fights(guard, 0);
            host.Hit(guard, 200.f);
        });
        REQUIRE(host.IsActorDead(guard));
        party.As(party.Host(), [&] { host.Activates(FakeEngine::kPlayer, guard); });
        CHECK(host.LootMenuOf == guard); // the engine's own corpse loot still opens
    }
}

SCENARIO("A player dies holding a drawn sword: it stays in their hands, out of reach, and is theirs again on respawn", "[death][items]")
{
    constexpr uint32_t cIronSword = 0x00012EB7;
    Party party(1, Plugins);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    party.Agree("both players are present");
    party.As(party.Guest(), [&] {
        guest.GetsItem(FakeEngine::kPlayer, cIronSword, 1);
        guest.Equips(FakeEngine::kPlayer, cIronSword, FakeEngine::kRightHand);
        guest.Draws(FakeEngine::kPlayer, true);
    });
    uint32_t guard{};
    party.As(party.Host(), [&] {
        guard = host.LoadNpc(kGuard, kSmoke, {750.f, 800.f, 0.f});
        host.Fights(guard, FakeEngine::kPlayer);
    });
    party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
    party.Until([&] { return DeadPlayerCopies(host) == 1; }, "the host's copy of the guest dies");
    Frames(party, 60);

    THEN("nothing fell: no sword lies on either game, and the guest still holds it")
    {
        CHECK(guest.Loose.empty());
        CHECK(host.Loose.empty());
        CHECK(guest.CountOf(FakeEngine::kPlayer, cIronSword) == 1);
        CHECK(guest.Worn(FakeEngine::kPlayer).contains({0, cIronSword, false}));
    }

    WHEN("combat ends and the guest respawns")
    {
        party.As(party.Host(), [&] { host.Fights(guard, 0); });
        auto& death = party.Guest().ctx().at<DeathService>();
        party.Until([&] { return !death.IsDown(); }, "the guest respawns after ten clear seconds", {}, nullptr, std::chrono::seconds(30));
        THEN("the sword is in their hands, on their game and on the host's copy")
        {
            CHECK(guest.CountOf(FakeEngine::kPlayer, cIronSword) == 1);
            CHECK(guest.Worn(FakeEngine::kPlayer).contains({0, cIronSword, false}));
            party.Until([&] { return PlayerCopy(host) && host.Worn(PlayerCopy(host)).contains({0, cIronSword, false}); },
                        "the respawned guest's copy holds the sword");
        }
    }
}

// Skyrim, 2026-11-22 (physics.md, "A revived player's ragdoll stays in the world"): a graph whose ragdoll is in the
// world at its update is listed for the step, and the step's ragdoll pass (63562) puts back any body taken out since.
SCENARIO("A death's ragdoll taken out in our update comes back at the step; queued, it stays out", "[death][physics]")
{
    Party party(1, Plugins);
    auto& guest = Party::Engine(party.Guest());
    party.Agree("the players are present");
    party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
    party.Until([&] { return guest.Actors.at(FakeEngine::kPlayer).RagdollInWorld; }, "the guest's death puts its ragdoll in the world");
    Frames(party, 2);
    party.As(party.Guest(), [&] { guest.RemoveRagdollAtOnce(FakeEngine::kPlayer); });
    Frames(party, 2);
    CHECK(guest.Actors.at(FakeEngine::kPlayer).RagdollInWorld);
    party.As(party.Guest(), [&] { guest.EndPlayerRagdoll(); });
    Frames(party, 2);
    CHECK_FALSE(guest.Actors.at(FakeEngine::kPlayer).RagdollInWorld);
}

SCENARIO("A revived guest's skeleton stays on its feet after it travels", "[death][physics]")
{
    Party party(1, Plugins);
    auto& guest = Party::Engine(party.Guest());
    party.Agree("the players are present");
    party.As(party.Guest(), [&] { guest.PlayerStands(kSmoke, {-300.f, 100.f, 0.f}); });
    party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
    auto& death = party.Guest().ctx().at<DeathService>();
    party.Until([&] { return death.IsDown(); }, "the guest is down");
    party.Until([&] { return guest.Actors.at(FakeEngine::kPlayer).RagdollInWorld; }, "its death puts its ragdoll in the world");
    party.Until([&] { return !death.IsDown(); }, "the guest respawns", {}, nullptr, std::chrono::seconds(30));
    Frames(party, 10);
    // A trip somewhere 2,100 units lower (QASmoke to Riverwood, as kill-moves-cross then host-rides-horse did).
    party.As(party.Guest(), [&] { guest.PlayerStands(kSmoke, {-300.f, 100.f, -2100.f}); });
    Frames(party, 10);
    CHECK_FALSE(guest.Actors.at(FakeEngine::kPlayer).RagdollInWorld);
    CHECK(guest.PelvisAboveFeet(FakeEngine::kPlayer) == Approx(71.f));
}
