// Combat across games: a hit on another game's actor is a request its owner applies, with the kill credited to
// the attacker (ActorValueService); a projectile replays from the shooter's copies (CombatService).
#include "Party.h"
#include "Fixtures.h"
#include <actorstate/AiStateChangeEvent.h>

namespace
{
constexpr uint32_t kSmoke = 0x00031D2E;
constexpr uint32_t kGuard = 0x0001A67C;
constexpr uint32_t kFirebolt = 0x0001C789;
constexpr uint32_t kFollower = 0x000A2C8E; // Lydia
constexpr uint32_t kFireboltProjectile = 0x0010FBED;
constexpr uint32_t kStormBolt = 0x000E4CB7;  // StormCallLightningBolt01, cast by magicProjectileStormScript
constexpr uint32_t kStormBoltProjectile = 0x000E4CB5; // ShockBoltAimStorm, a beam that makes no explosion
constexpr uint32_t kStormActivator = 0xFF000900; // the script's PlaceAtMe'd activator in the sky
constexpr uint32_t kVilkas = 0x0001A695, kVilkasBase = 0x0001A694;
constexpr uint32_t kSinkhole = 0x0009C5E1; // another interior

} // namespace

SCENARIO("A guest's sword on a host NPC: the host's game applies it, and the kill is the guest's", "[combat]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());

    uint32_t guard = 0;
    party.As(party.Host(), [&] { guard = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1 && PlayerCopy(host) != 0; },
                "each game has the other's actors");
    party.Agree("the games agree on the guard");
    const auto cCopy = [&] { return guest.CopiesOf(kGuard)[0]; };
    const float cFull = host.GetActorValue(guard, FakeEngine::kHealth);

    party.As(party.Guest(), [&] { guest.Strikes(FakeEngine::kPlayer, cCopy(), 30.f); });
    party.Until([&] { return host.GetActorValue(guard, FakeEngine::kHealth) == cFull - 30.f; },
                "the host's guard takes the hit");
    THEN("the guest's copy took nothing itself, and the guest sees the guard's health bar")
    {
        CHECK(guest.GetActorValue(cCopy(), FakeEngine::kHealth) <= cFull);
        CHECK(std::ranges::count(guest.HealthBarsShown, cCopy()) >= 1);
    }

    party.As(party.Guest(), [&] { guest.Strikes(FakeEngine::kPlayer, cCopy(), cFull); });
    party.Until([&] { return host.IsActorDead(guard); }, "the host's guard dies of the guest's blow");
    CHECK(host.Actors.at(guard).KilledBy == PlayerCopy(host));
    party.Agree("the guest's copy of the guard dies with it");
}

SCENARIO("A guest's fire bolt flies on the host's game", "[combat]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopy(host) != 0; }, "the host's game has the guest's player");

    party.As(party.Guest(), [&] { guest.Shoots(FakeEngine::kPlayer, kFirebolt, kFireboltProjectile, {10.f, 20.f, 120.f}); });
    party.Until(
        [&] {
            return std::ranges::any_of(host.Shots, [&](const auto& acShot) {
                return acShot.Shooter == PlayerCopy(host) && acShot.Spell == kFirebolt &&
                       glm::distance(acShot.Origin, glm::vec3(10.f, 20.f, 120.f)) < 1.f;
            });
        },
        "the host's copy of the guest launches the same bolt from the same place");
    THEN("the guest's own bolt is not sent back to it") CHECK(guest.Shots.size() == 1);
}

SCENARIO("A storm bolt a script casts from an activator shows on every game", "[combat]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return PlayerCopy(host) != 0 && PlayerCopy(guest) != 0; }, "each game has the other's player");
    const auto cShows = [](const FakeEngine& acEngine, const glm::vec3& acOrigin) {
        return std::ranges::any_of(acEngine.Shots, [&](const auto& acShot) {
            return acShot.Shooter == 0 && acShot.Spell == kStormBolt && glm::distance(acShot.Origin, acOrigin) < 1.f;
        });
    };

    // Storm Call on an NPC: the host's game runs the effect's script.
    party.As(party.Host(), [&] { host.ObjectShoots(kStormActivator, kStormBolt, kStormBoltProjectile, kSmoke, {10.f, 20.f, 3600.f}); });
    party.Until([&] { return cShows(guest, {10.f, 20.f, 3600.f}); },
                "the guest's game launches the host's bolt from the same place, with no shooter to apply it");
    CHECK(host.Shots.size() == 1);

    // Storm Call on the guest's own player: the guest's game runs it.
    party.As(party.Guest(), [&] { guest.ObjectShoots(kStormActivator + 1, kStormBolt, kStormBoltProjectile, kSmoke, {-30.f, 5.f, 3600.f}); });
    party.Until([&] { return cShows(host, {-30.f, 5.f, 3600.f}); }, "the host's game launches the guest's bolt");
    CHECK(guest.Shots.size() == 2);

    // An object's shot of any kind goes too: one with no spell (an arrow trap's dart), a firebolt from an object.
    party.As(party.Host(), [&] {
        host.ObjectShoots(kStormActivator + 2, 0, kFireboltProjectile, kSmoke, {0.f, 0.f, 0.f});
        host.ObjectShoots(kStormActivator + 3, kFirebolt, kFireboltProjectile, kSmoke, {0.f, 0.f, 0.f});
        host.ObjectShoots(kStormActivator, kStormBolt, kStormBoltProjectile, kSmoke, {50.f, 50.f, 3600.f});
    });
    party.Until([&] { return cShows(guest, {50.f, 50.f, 3600.f}); }, "the guest's game launches the next bolt");
    THEN("the arrow and the exploding shot were sent too, with no shooter")
    {
        CHECK(std::ranges::any_of(guest.Shots, [](const auto& acShot) { return acShot.Spell == 0 && acShot.Shooter == 0; }));
        CHECK(guest.Shots.size() == 5);
    }
}

SCENARIO("A host NPC whose combat group targets a player is an enemy on that player's compass", "[combat][compass]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());

    uint32_t wolf = 0, follower = 0;
    party.As(party.Host(), [&] {
        wolf = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f});
        follower = host.LoadNpc(kFollower, kSmoke, {60.f, 40.f, 0.f});
    });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1 && PlayerCopy(host) != 0; },
                "each game has the other's actors");
    const auto cCopy = [&] { return guest.CopiesOf(kGuard)[0]; };

    // Skyrim (compass-enemies-on-guest): the wolf bit the follower while its group targeted the host.
    party.As(party.Host(), [&] {
        host.Fights(wolf, follower);
        host.GroupTargets(wolf, {follower, FakeEngine::kPlayer});
    });
    party.Until([&] { return host.CompassEnemies() == std::vector{wolf}; }, "the host's compass shows the wolf");
    for (int i = 0; i < 30; ++i)
        party.Frame();
    CHECK(guest.CompassEnemies().empty()); // its group has not seen the guest

    party.As(party.Host(), [&] { host.GroupTargets(wolf, {follower, FakeEngine::kPlayer, PlayerCopy(host)}); });
    party.Until([&] { return guest.CompassEnemies() == std::vector{cCopy()}; },
                "the guest's compass shows the wolf once its group targets the guest");

    // 41240 asks no combat state: a member whose own state reads 0 stays while its group targets the player.
    party.As(party.Host(), [&] {
        host.Fights(wolf, 0);
        host.GroupTargets(wolf, {FakeEngine::kPlayer, PlayerCopy(host)});
    });
    CHECK(host.GetActorAiFields(wolf).CombatState == 0);
    party.Until([&] { return guest.GetActorAiFields(cCopy()).CombatState == 0; }, "the guest has the wolf's state 0");
    THEN("both compasses keep the wolf its group still sets on the players")
    {
        CHECK(host.CompassEnemies() == std::vector{wolf});
        CHECK(guest.CompassEnemies() == std::vector{cCopy()});
    }

    party.As(party.Host(), [&] { host.GroupTargets(wolf, {}); });
    party.Until([&] { return host.CompassEnemies().empty() && guest.CompassEnemies().empty(); },
                "the fight ends on both compasses");
}

SCENARIO("Copies of one host combat group hold one group on the guest's game", "[combat][copy-combat]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());

    uint32_t first = 0, second = 0;
    party.As(party.Host(), [&] {
        first = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f});
        second = host.LoadNpc(kGuard, kSmoke, {60.f, 40.f, 0.f});
    });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 2 && PlayerCopy(host) != 0; }, "each game has the other's actors");

    party.As(party.Host(), [&] {
        host.Actors.at(first).GroupId = host.Actors.at(second).GroupId = 7;
        host.Fights(first, FakeEngine::kPlayer);
        host.Fights(second, PlayerCopy(host));
    });
    const auto cKeys = [&] {
        std::set<uint64_t> keys;
        for (const uint32_t cCopy : guest.CopiesOf(kGuard))
            keys.insert(guest.Actors.at(cCopy).CopyGroupKey);
        return keys;
    };
    party.Until([&] { return cKeys().size() == 1 && *cKeys().begin() != 0; }, "both copies hold the host's one group");
    // Each copy fights its own owner's target in it.
    THEN("the guest's player is in combat") CHECK(guest.PlayerFlaggedInCombat());

    party.As(party.Host(), [&] {
        host.Fights(first, 0);
        host.Fights(second, 0);
    });
    party.Until([&] { return cKeys() == std::set<uint64_t>{0} && !guest.PlayerFlaggedInCombat(); },
                "the fight ends: the copies leave the group");
}

SCENARIO("A player's copy is in combat while its player's own group holds enemies", "[combat][copy-combat]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());

    uint32_t guard = 0;
    party.As(party.Host(), [&] { guard = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1 && PlayerCopy(guest) != 0; }, "each game has the other's actors");

    // Skyrim (copy-regen-rate-in-combat): the host's player's copy reads in combat, as the regen rate asks (38460).
    party.As(party.Host(), [&] { host.Fights(FakeEngine::kPlayer, guard); });
    party.Until([&] { return guest.GetActorAiFields(PlayerCopy(guest)).CombatState == 1; }, "the host's player's copy is in combat");
    CHECK(guest.Actors.at(PlayerCopy(guest)).GroupTargets == std::vector{guest.CopiesOf(kGuard)[0]});
    CHECK_FALSE(guest.PlayerFlaggedInCombat()); // that group targets the guard, not the guest

    // Its own group searching: 38556 reads 2, and so does its copy.
    party.As(party.Host(), [&] { host.Actors.at(FakeEngine::kPlayer).Ai.CombatState = 2; });
    party.As(party.Host(), [&] { World::Get().GetRunner().Trigger(AiStateChangeEvent{FakeEngine::kPlayer}); });
    party.Until([&] { return guest.GetActorAiFields(PlayerCopy(guest)).CombatState == 2; }, "the copy searches with its player");

    party.As(party.Host(), [&] { host.Fights(FakeEngine::kPlayer, 0); });
    party.Until([&] { return guest.GetActorAiFields(PlayerCopy(guest)).CombatState == 0; }, "out of combat with its player");
}

SCENARIO("A player's copy is in combat while a group targets its player, with no group of its own", "[combat][copy-combat]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());

    uint32_t wolf = 0;
    party.As(party.Host(), [&] { wolf = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1 && PlayerCopy(guest) != 0; }, "each game has the other's actors");

    // Skyrim (bystander-player-copy-in-combat): the wolf fights the guest's player, its group targets both players, so
    // the host's player is in combat (41238) with no group of its own (41261: only for an enemy targeting it).
    party.As(party.Host(), [&] {
        host.Fights(wolf, PlayerCopy(host));
        host.GroupTargets(wolf, {PlayerCopy(host), FakeEngine::kPlayer});
    });
    party.Until([&] { return host.PlayerFlaggedInCombat() && host.GetActorAiFields(FakeEngine::kPlayer).CombatState == 1; },
                "the host's player is in combat");
    CHECK_FALSE(host.Actors.at(FakeEngine::kPlayer).GroupId); // no group of its own
    party.Until([&] { return guest.GetActorAiFields(PlayerCopy(guest)).CombatState == 1; },
                "the host's player's copy is in combat too");
    THEN("its copy's group holds the wolf, as the host's player's foes")
    CHECK(guest.Actors.at(PlayerCopy(guest)).GroupTargets == guest.CopiesOf(kGuard));

    // A second enemy's group targets it while the flag stays on: the copy's group takes it too.
    uint32_t second = 0;
    party.As(party.Host(), [&] { second = host.LoadNpc(kGuard, kSmoke, {60.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 2; }, "the guest has the second enemy");
    party.As(party.Host(), [&] { host.GroupTargets(second, {FakeEngine::kPlayer}); });
    party.Until([&] { return guest.Actors.at(PlayerCopy(guest)).GroupTargets.size() == 2; },
                "the copy's group holds both enemies");
    party.As(party.Host(), [&] { host.GroupTargets(second, {}); });

    party.As(party.Host(), [&] { host.GroupTargets(wolf, {PlayerCopy(host)}); });
    party.Until([&] { return guest.GetActorAiFields(PlayerCopy(guest)).CombatState == 0; },
                "out of combat once no group targets its player");
}

SCENARIO("A player's copy stays in combat with its player whose foes are left behind", "[combat][copy-combat]")
{
    // Skyrim (copy-leaves-water-with-owner, dive-client-player): the river's wolves fight the host's player, the party
    // leaves them; their group still targets the host's player (in combat, regen 1.75) where no copy of them is.
    Party party(1, [](FakeEngine& aEngine) {
        SmokeWorld(aEngine);
        aEngine.PlaceNpc(kVilkas, kVilkasBase, kSmoke, {100.f, 0.f, 0.f});
    });
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    party.Until([&] { return guest.IsActorCopy(kVilkas) && PlayerCopy(guest) != 0; }, "each game has the other's actors");

    party.As(party.Host(), [&] { host.Fights(kVilkas, FakeEngine::kPlayer); });
    party.Until([&] { return guest.GetActorAiFields(PlayerCopy(guest)).CombatState == 1; }, "the host's player's copy is in combat");

    party.As(party.Host(), [&] { host.PlayerTravels(kSinkhole, {10.f, 10.f, 0.f}); });
    party.Until([&] { return guest.Actors.at(FakeEngine::kPlayer).Cell == kSinkhole && guest.Actors.at(PlayerCopy(guest)).Cell == kSinkhole; },
                "the party arrives in the sinkhole");
    party.Run(2000.0);
    REQUIRE(host.GetActorAiFields(FakeEngine::kPlayer).CombatState == 1);
    THEN("its copy is in combat with it, holding a group with no target here")
    {
        CHECK(guest.GetActorAiFields(PlayerCopy(guest)).CombatState == 1);
        party.Agree("the games agree on the host's player in combat");
    }

    party.As(party.Host(), [&] { host.Fights(kVilkas, 0); });
    party.Until([&] { return guest.GetActorAiFields(PlayerCopy(guest)).CombatState == 0; }, "out of combat with its player");
}
