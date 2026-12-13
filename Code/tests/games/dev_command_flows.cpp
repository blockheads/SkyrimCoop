#include <copy/rules/Population.h>
#include <fake/FakeDeveloper.h>
#include <fake/FakeWorld.h>
#include <fake/FixtureGame.h>
#include <format>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
struct Commands
{
    FakeDeveloper home, away;
    FakeWorld objects;
    FixtureGame host{world, ana, ana, first,
                     {.inventory = home.inventory, .copies = &home.copies, .objects = &objects, .developer = &home}};
    Game guest{world, ben, ana, second, {.inventory = away.inventory, .copies = &away.copies, .developer = &away}};
    uint64_t now{1000};

    Commands()
    {
        home.console = host.Objects().Inputs();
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

TEST_CASE_METHOD(Commands, "The host's /spawn lets Skyrim roll each leveled wolf and shares each result once",
                 "[dev-commands][spawn][req:features/tools:R6]")
{
    const auto start = home.nextForm;
    const auto before = away.copies.actors.size();
    // Nine already exceeds the shared console's eight-object limit.
    const auto count = GENERATE(2u, 9u);
    Run(host, std::format("/spawn wolf {}", count));
    CHECK(away.lines.empty());
    CHECK(home.lines == std::vector<std::string>{std::format("player.placeatme B83C2 {}", count)});
    CHECK(objects.spawned.empty());
    REQUIRE(home.nextForm == start + count);
    REQUIRE(away.copies.actors.size() == before + count);
    for (uint32_t i = 0; i < count; ++i)
        CHECK(away.copies.actors.at(NpcSubject(start + i)).looks.base == 0xb83c2);
}

TEST_CASE_METHOD(Commands, "A host console placement rolls a plugin NPC list absent from the chat presets",
                 "[dev-commands][console][req:features/tools:R6]")
{
    const auto start = home.nextForm;
    home.Console("player.placeatme FE001237 1");
    Settle();
    CHECK(objects.spawned.empty());
    REQUIRE(home.nextForm == start + 1);
    CHECK(away.copies.actors.at(NpcSubject(start)).looks.base == 0xfe001237);
}

TEST_CASE_METHOD(Commands, "The host's /spawn still places a concrete troll through the shared world edit once",
                 "[dev-commands][spawn][req:features/tools:R6]")
{
    constexpr uint32_t troll = 0x23aba;
    const auto start = home.nextForm;
    objects.sites[first.actor] = {0x13487, 0, {90, 55, 20}};
    objects.npcs.insert(troll);
    objects.onSpawn = [&](uint32_t base, const DropSite&) { home.Place(base, 1); };
    Run(host, "/spawn troll");
    CHECK(objects.spawned == std::vector{troll});
    CHECK(away.lines.empty());
    REQUIRE(home.nextForm == start + 1);
    CHECK(away.copies.actors.at(NpcSubject(start)).looks.base == troll);
}

TEST_CASE_METHOD(Commands, "A guest's /spawn places the wolves at its character in the host's game; the guest sees copies",
                 "[dev-commands][req:features/tools:R6][req:general/same-on-every-game:R1]")
{
    const auto copy = home.copies.actors.at(second.actor).key;
    const auto firstWolf = home.nextForm;
    Run(guest, "/spawn wolf 2");
    CHECK(away.lines.empty());
    CHECK(home.nextForm == firstWolf + 2);
    CHECK(objects.spawned.empty());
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
