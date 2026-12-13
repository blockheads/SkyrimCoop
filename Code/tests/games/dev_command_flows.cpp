#include <copy/rules/Population.h>
#include <fake/FakeDeveloper.h>
#include <fake/FixtureGame.h>
#include <format>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
struct Commands
{
    FakeDeveloper home, away;
    FixtureGame host{world, ana, ana, first, {.inventory = home.inventory, .copies = &home.copies, .developer = &home}};
    Game guest{world, ben, ana, second, {.inventory = away.inventory, .copies = &away.copies, .developer = &away}};
    uint64_t now{1000};

    Commands()
    {
        REQUIRE(host.Join(ana, {first}));
        REQUIRE(host.Join(ben, {second}));
        host.Actors().Report(Dressed(first));
        guest.Actors().Report(Dressed(second));
        Settle();
        static_cast<void>(host.Tools().DrainChat());
        static_cast<void>(guest.Tools().DrainChat());
    }

    void Settle()
    {
        for (int i = 0; i < 16; ++i)
        {
            now += 25;
            for (auto& packet : guest.Outgoing())
                host.Bind(ben).Receive(std::move(packet.bytes));
            host.UpdateAt(now);
            for (auto& packet : host.Outgoing())
                guest.Bind(ana).Receive(std::move(packet.bytes));
            guest.UpdateAt(now);
            host.BetweenFrames();
            guest.BetweenFrames();
        }
    }

    void Run(Game& aSender, std::string_view aLine)
    {
        REQUIRE(aSender.Tools().Submit(aLine).action == ChatAction::Ignore);
        Settle();
    }
};
} // namespace

TEST_CASE_METHOD(Commands, "A guest's /heal heals every player, each on its own game",
                 "[dev-commands][req:features/tools:R6][req:features/tools:R2]")
{
    Run(guest, "/heal");
    CHECK(home.lines == away.lines);
    CHECK(home.lines.size() == 3);
    CHECK(std::ranges::count(away.lines, "player.restoreav health 100000") == 1);
    const auto lines = host.Tools().DrainChat();
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].system);
    CHECK(lines[0].text == "Ria used /heal.");
    CHECK(guest.Tools().DrainChat() == lines);
}

TEST_CASE_METHOD(Commands, "A guest's /spawn places the wolves at its character in the host's game; the guest sees copies",
                 "[dev-commands][req:features/tools:R6][req:general/same-on-every-game:R1]")
{
    const auto copy = home.copies.actors.at(second.actor).key;
    const auto firstWolf = home.nextForm;
    Run(guest, "/spawn wolf 2");
    CHECK(away.lines.empty());
    CHECK(home.lines == std::vector<std::string>{std::format("{:08X}.placeatme B83C2 2", copy.form)});
    for (uint32_t i = 0; i < 2; ++i)
    {
        const auto& wolf = away.copies.actors.at(NpcSubject(firstWolf + i));
        CHECK(wolf.looks.base == 0xb83c2);
        CHECK_FALSE(wolf.state.dead);
    }
    Run(host, "/killall");
    CHECK(home.kills == 1);
    CHECK(away.kills == 0);
    for (uint32_t i = 0; i < 2; ++i)
        CHECK(away.copies.actors.at(NpcSubject(firstWolf + i)).state.dead);
    CHECK_FALSE(home.copies.actors.at(second.actor).state.dead);
    CHECK_FALSE(away.copies.actors.at(first.actor).state.dead);
}

TEST_CASE_METHOD(Commands, "A guest's /spawn horse places a horse at its character, the party's on both games",
                 "[dev-commands][req:features/tools:R6]")
{
    const auto form = home.nextForm;
    Run(guest, "/spawn horse");
    REQUIRE(home.horses);
    CHECK(home.at == home.copies.actors.at(second.actor).key);
    CHECK_FALSE(away.horses);
    CHECK(home.lines.empty());
    CHECK(home.horses->base == 0x109e3d);
    CHECK(home.horses->firstOffset < 300.f);
    CHECK(home.horses->owner == 0xdb1);
    CHECK(home.horses->faction == 0x68d78);
    CHECK(home.horses->rank == 1);
    const auto& horse = away.copies.actors.at(NpcSubject(form));
    CHECK(horse.looks.base == home.horses->base);
    CHECK(horse.state.mountOwner == home.horses->owner);
}

TEST_CASE_METHOD(Commands, "/killmove and /reset reach every game's kill move odds",
                 "[dev-commands][kill-move][req:features/tools:R6]")
{
    Run(guest, "/killmove 100");
    CHECK(home.odds == 100);
    CHECK(away.odds == 100);
    Run(host, "/reset");
    CHECK_FALSE(home.odds);
    CHECK_FALSE(away.odds);
    CHECK(home.lines == away.lines);
}

TEST_CASE_METHOD(Commands, "/god follows each game's own god mode: on stays on, a toggle turns it off, reset clears it",
                 "[dev-commands][req:features/tools:R6]")
{
    home.god = true;
    Run(guest, "/god on");
    CHECK(home.god);
    CHECK(home.toggles == 0);
    CHECK(away.god);
    Run(guest, "/god");
    CHECK_FALSE(home.god);
    CHECK_FALSE(away.god);
    home.god = true;
    Run(host, "/reset");
    CHECK_FALSE(home.god);
}

TEST_CASE_METHOD(Commands, "Invalid developer arguments stay local and never reach a console",
                 "[dev-commands][req:features/tools:R6]")
{
    Run(guest, "/spawn wolf 2;reset");
    Run(guest, "/killmove 101");
    Run(guest, "/spawn wolf 2\nreset");
    CHECK(guest.Tools().DrainChat().size() == 3);
    CHECK(host.Tools().DrainChat().empty());
    CHECK(home.lines.empty());
    CHECK(away.lines.empty());
    CHECK_FALSE(home.odds);
}
