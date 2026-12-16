#include <fake/TravelGames.h>
#include <string>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
struct PartyCombat : TravelGames
{
    PartyCombat()
    {
        DressPlayers();
        auto target = Dressed(thirdTraveler);
        target.looks.name = "Aela";
        other.game.Actors().Report(target);
        host.Actors().Report(Dressed(guard));
        Frames(12);
        REQUIRE(host.Tools().Name(cy) == "Aela");
        for (auto* side : {&home, &away, &other})
        {
            side->native.signals.clear(); // Ignore the join placements.
            static_cast<void>(side->game.Tools().DrainChat());
        }
    }

    void Attack()
    {
        // Only the host's NPC reports the fight. All three characters still report clear.
        home.combat.local[guard.actor] = {guard, 1, 77, thirdTraveler, {thirdTraveler}};
        Frames(12);
        REQUIRE(host.InCombat(cy));
        REQUIRE_FALSE(host.InCombat(ben));
        REQUIRE_FALSE(host.InCombat(ana));
    }
};
} // namespace

TEST_CASE_METHOD(PartyCombat, "A fight stops a wait or sleep before it starts and only the starter hears why",
                 "[party-combat][time][wait][rest-refusal][req:party/the-partys:R7][req:features/time:R1]"
                 "[req:features/combat:R2][req:general/own-game-first:R2][req:features/tools:R2]")
{
    const bool hostStarts = GENERATE(false, true);
    auto& starter = hostStarts ? home : away;
    auto& follower = hostStarts ? away : home;
    other.clock.ready = false;
    SECTION("The guard already has another guest under attack")
    {
        Attack();
        starter.clock.open = true;
        starter.game.Time().Choose({2});
        Frames(8);
        CHECK(follower.clock.stops == 0);
        CHECK(other.clock.stops == 0);
    }
    SECTION("The guard attacks while the sleep menus are opening")
    {
        starter.game.Time().Choose({2, true});
        Frames(8);
        REQUIRE(other.clock.open);
        REQUIRE(home.clock.starts == 0);
        Attack();
    }
    SECTION("Another player's own game is the only one reporting combat")
    {
        other.clock.local.combat = true;
        Frames(4);
        starter.clock.open = true;
        starter.game.Time().Choose({2});
    }
    other.clock.ready = true;
    Frames(12);
    for (const auto* side : {&home, &away, &other})
    {
        CHECK_FALSE(side->clock.open);
        CHECK(side->clock.starts == 0);
        CHECK(side->clock.elapsed == 0);
    }
    CHECK(starter.clock.stops == 1);
    const auto lines = starter.game.Tools().DrainChat();
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().system);
    CHECK(lines.front().text.find("combat") != std::string::npos);
    CHECK(follower.game.Tools().DrainChat().empty());
    CHECK(other.game.Tools().DrainChat().empty());

    home.combat.local.clear();
    other.clock.local.combat = false;
    Frames(12);
    REQUIRE_FALSE(host.InCombat());
    starter.game.Time().Choose({1});
    Frames(12);
    REQUIRE(home.clock.driver);
    CHECK(other.clock.remaining == 3600);
}

TEST_CASE_METHOD(PartyCombat, "A dead guest's last combat report cannot hold up the living players' wait",
                 "[party-combat][time][wait][death][req:party/the-partys:R7][req:features/time:R1]")
{
    other.clock.local.combat = true;
    Attack();
    host.SetPlayer(cy, {thirdTraveler, false});
    Frames(8);
    REQUIRE_FALSE(host.InCombat());
    guest.Time().Choose({1});
    Frames(12);
    REQUIRE(home.clock.driver);
    CHECK(away.clock.remaining == 3600);
}

TEST_CASE_METHOD(PartyCombat, "A guard attacking a guest blocks fast travel even when every native check is clear",
                 "[party-combat][travel][fast-travel][req:party/the-partys:R7][req:features/travel:R1]"
                 "[req:features/combat:R2]")
{
    away.native.markers.emplace(88, road);
    away.native.skippedHours = 2;
    SECTION("The guard already has the guest under attack")
    {
        Attack();
        away.native.queue = QueuedMove{{}, 88};
    }
    SECTION("The guard starts fighting as the host answers the last check")
    {
        away.native.queue = QueuedMove{{}, 88};
        Frames(2);
        REQUIRE(away.native.checks == 1);
        REQUIRE(other.native.checks == 1);
        REQUIRE(home.native.checks == 0);
        now += 100; // The next combat observation accompanies the host's answer.
        Attack();
        REQUIRE(home.native.checks == 1);
    }
    SECTION("Aela fights the guard when the leader's reply arrives but is clear by the end of the batch")
    {
        away.native.queue = QueuedMove{{}, 88};
        Frames(2);
        REQUIRE(away.native.checks == 1);
        REQUIRE(other.native.checks == 1);
        other.combat.local[thirdTraveler.actor] = {thirdTraveler, 1, 77, guard, {guard}};
        other.Frame(now += 100);
        for (auto& packet : other.game.Outgoing())
            host.Bind(cy).Receive(std::move(packet.bytes));
        // Frames delivers the leader's queued reply before Aela's next observation.
        other.combat.local.clear();
        other.Frame(now += 100);
    }
    Frames(12);
    Together(inn);
    CHECK(away.native.cancelled == 1);
    CHECK_FALSE(away.native.queue);
    CHECK(home.clock.advances == 0);
    for (auto* side : {&home, &away, &other})
    {
        CHECK(side->native.nativeMoves == 0);
        CHECK(side->native.signals.empty());
        const auto lines = side->game.Tools().DrainChat();
        REQUIRE(lines.size() == 1);
        CHECK(lines.front().system);
        CHECK(lines.front().text.find("Aela") != std::string::npos);
        CHECK(lines.front().text.find("combat") != std::string::npos);
    }

    away.native.queue = QueuedMove{cave, 0, true};
    Frames(12);
    Together(cave);
    home.combat.local.clear();
    Frames(12);
    REQUIRE_FALSE(host.InCombat());
    away.native.queue = QueuedMove{{}, 88};
    Frames(15);
    Together(road);
    CHECK(home.clock.advances == 1);
}
