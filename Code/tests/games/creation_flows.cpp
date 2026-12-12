#include <catch2/catch.hpp>
#include <fake/FakeCreation.h>
#include <join/CreationRun.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
using Call = FakeCreation::Call;
using State = CreationRun::State;

struct Creator
{
    FakeCreation game;
    CreationRun run{game};
    uint64_t now{};

    State Frame(uint64_t aElapsed = 1)
    {
        now += aElapsed;
        return run.Pump(now);
    }

    void RequestMenu()
    {
        game.menus = {.mainMenu = true};
        game.inRoom = game.dressed = false;
        REQUIRE(run.Start(now));
        REQUIRE(Frame() == State::Creating);
        game.menus = {};
        game.inRoom = true;
        REQUIRE(Frame() == State::Creating);
        game.dressed = true;
        REQUIRE(Frame() == State::Creating);
        REQUIRE_FALSE(game.calls.empty());
        REQUIRE(game.calls.back() == Call::Open);
    }

    void RequestSpells()
    {
        RequestMenu();
        game.menus.raceMenu = true;
        REQUIRE(Frame() == State::Creating);
        game.named = true;
        game.menus = {};
        REQUIRE(Frame() == State::Creating);
        REQUIRE(Frame() == State::Creating);
        REQUIRE(game.spells);
    }

    void BeginSettling()
    {
        RequestSpells();
        *game.spells = true;
        REQUIRE(Frame() == State::Creating);
    }
};
} // namespace

TEST_CASE_METHOD(Creator, "A guest from a running game leaves it once and waits for the room, outfit and name",
                 "[join][creation][req:features/session:R2][req:features/session:E10]")
{
    REQUIRE(run.Start(now));
    CHECK_FALSE(run.Displaced());
    REQUIRE(Frame() == State::Creating);
    CHECK(run.Displaced());
    CHECK_FALSE(run.Start(now));
    CHECK(Frame() == State::Creating);
    CHECK(game.calls == std::vector{Call::Return});
    game.menus = {.loading = true, .mainMenu = true};
    CHECK(Frame() == State::Creating);
    CHECK(game.calls == std::vector{Call::Return});
    game.menus.loading = false;
    CHECK(Frame() == State::Creating);
    game.menus = {.loading = true};
    CHECK(Frame() == State::Creating);
    CHECK(game.roomReads == 0);
    game.menus = {};
    CHECK(Frame() == State::Creating);
    CHECK(game.calls == std::vector{Call::Return, Call::Enter});

    game.inRoom = true;
    CHECK(Frame() == State::Creating);
    CHECK(Frame() == State::Creating);
    CHECK(game.dressReads == 1);
    game.dressed = true;
    CHECK(Frame() == State::Creating);
    CHECK(Frame() == State::Creating);
    CHECK(game.calls == std::vector{Call::Return, Call::Enter, Call::Dress, Call::Open});

    game.menus.raceMenu = true;
    CHECK(Frame(200000) == State::Creating);
    CHECK(Frame(200000) == State::Creating);
    game.named = true;
    game.menus = {.naming = true};
    CHECK(Frame(200000) == State::Creating);
    game.menus = {};
    CHECK(Frame() == State::Creating);
    CHECK(game.calls.back() == Call::Watch);
    CHECK(Frame() == State::Creating);
    REQUIRE(game.spells);
    CHECK(Frame() == State::Creating);
    CHECK(game.startupReads == 0);

    game.startup.revision = 31;
    *game.spells = true;
    CHECK(Frame() == State::Creating);
    CHECK(game.startupReads == 1);
    CHECK(Frame(4999) == State::Creating);
    ++game.startup.revision;
    CHECK(Frame() == State::Creating);
    CHECK(Frame(4999) == State::Creating);
    CHECK(Frame() == State::Completed);
    CHECK(run.Displaced());
    run.Cancel();
    CHECK(Frame() == State::Completed);
    CHECK(game.calls ==
          std::vector{Call::Return, Call::Enter, Call::Dress, Call::Open, Call::Watch, Call::Spells, Call::End});
}

TEST_CASE_METHOD(Creator, "Missing start data or a refused fade leaves the original game in place",
                 "[join][creation][req:features/session:R2][req:features/session:R6]")
{
    game.available = false;
    REQUIRE(run.Start(now));
    CHECK(Frame() == State::Failed);
    CHECK_FALSE(run.Displaced());
    CHECK(game.calls == std::vector{Call::End});

    game.available = true;
    game.refuse = Call::Return;
    REQUIRE(run.Start(now));
    CHECK(Frame() == State::Creating);
    CHECK(Frame() == State::Failed);
    CHECK_FALSE(run.Displaced());
    CHECK(game.calls == std::vector{Call::End, Call::Return, Call::End});
}

TEST_CASE_METHOD(Creator, "A cancelled fade returns to the menu without starting the temporary world",
                 "[join][creation][req:features/session:R2][req:features/session:R4]")
{
    REQUIRE(run.Start(now));
    REQUIRE(Frame() == State::Creating);
    run.Cancel();
    CHECK(Frame() == State::Creating);
    CHECK(run.Displaced());
    game.menus = {.loading = true, .mainMenu = true};
    CHECK(Frame() == State::Creating);
    CHECK(game.calls == std::vector{Call::Return});
    game.menus.loading = false;
    CHECK(Frame() == State::Failed);
    CHECK(game.calls == std::vector{Call::Return, Call::End});
}

TEST_CASE_METHOD(Creator, "Cancellation at room submission or during loading waits for a safe return",
                 "[join][creation][req:features/session:R2][req:features/session:R4]")
{
    game.menus.mainMenu = true;
    REQUIRE(run.Start(now));
    SECTION("The native call reports a lost session before returning")
    {
        game.onEnter = [this] { run.Cancel(); };
        REQUIRE(Frame() == State::Creating);
    }
    SECTION("The invite is refused as loading begins")
    {
        REQUIRE(Frame() == State::Creating);
        run.Cancel();
    }
    REQUIRE(run.Displaced());
    game.menus = {.loading = true};
    CHECK(Frame() == State::Creating);
    CHECK_FALSE(run.Start(now));
    CHECK(game.roomReads == 0);
    CHECK(game.calls == std::vector{Call::Enter});
    game.menus = {};
    CHECK(Frame() == State::Creating);
    game.inRoom = true;
    CHECK(Frame() == State::Failed);
    CHECK(Frame() == State::Failed);
    CHECK(game.calls == std::vector{Call::Enter, Call::End});
}

TEST_CASE_METHOD(Creator, "A cancelled outfit waits for the two equips without opening the creator",
                 "[join][creation][req:features/session:R2][req:features/session:R4]")
{
    game.menus.mainMenu = true;
    REQUIRE(run.Start(now));
    REQUIRE(Frame() == State::Creating);
    game.menus = {};
    game.inRoom = true;
    REQUIRE(Frame() == State::Creating);
    run.Cancel();
    CHECK(Frame() == State::Creating);
    game.dressed = true;
    CHECK(Frame() == State::Failed);
    CHECK(game.calls == std::vector{Call::Enter, Call::Dress, Call::End});
}

TEST_CASE_METHOD(Creator, "A refused join lets the player finish the race menu without submitting spells",
                 "[join][creation][req:features/session:R2][req:features/session:R4][req:features/session:R6]")
{
    RequestMenu();
    CHECK(game.calls == std::vector{Call::Enter, Call::Dress, Call::Open});
    SECTION("The request is queued but the menu has not appeared yet")
    {
        run.Cancel();
        CHECK(Frame() == State::Creating);
        game.menus.raceMenu = true;
    }
    SECTION("The player is already choosing a race")
    {
        game.menus.raceMenu = true;
        REQUIRE(Frame() == State::Creating);
        REQUIRE(game.calls.back() == Call::Watch);
        run.Cancel();
    }
    const auto before = game.calls;
    CHECK(Frame() == State::Creating);
    run.Cancel();
    game.menus = {.naming = true};
    game.named = true;
    CHECK(Frame(200000) == State::Creating);
    CHECK(game.calls == before);
    CHECK_FALSE(run.Start(now));
    game.menus = {};
    CHECK(Frame() == State::Failed);
    CHECK(Frame() == State::Failed);
    CHECK(run.Displaced());
    REQUIRE(game.calls.size() == before.size() + 1);
    CHECK(game.calls.back() == Call::End);
    CHECK_FALSE(game.spells);
}

TEST_CASE_METHOD(Creator, "A menu close alone never names the character or authorizes capture",
                 "[join][creation][req:features/session:R2]")
{
    RequestMenu();
    game.menus.raceMenu = true;
    game.named = true; // An earlier rename did not occur in this watch.
    REQUIRE(Frame() == State::Creating);
    REQUIRE_FALSE(game.named);
    game.menus = {};
    CHECK(Frame() == State::Failed);
    CHECK(game.calls == std::vector{Call::Enter, Call::Dress, Call::Open, Call::Watch, Call::End});
}

TEST_CASE_METHOD(Creator, "A native refusal ends exactly once without retrying the refused operation",
                 "[join][creation][req:features/session:R2][req:features/session:R6]")
{
    game.menus.mainMenu = true;
    REQUIRE(run.Start(now));
    SECTION("Room entry is refused")
    {
        game.refuse = Call::Enter;
        REQUIRE(Frame() == State::Creating);
        CHECK_FALSE(run.Displaced());
    }
    SECTION("Clothing is refused")
    {
        REQUIRE(Frame() == State::Creating);
        game.menus = {};
        game.inRoom = true;
        game.refuse = Call::Dress;
        REQUIRE(Frame() == State::Creating);
    }
    SECTION("The menu cannot open")
    {
        REQUIRE(Frame() == State::Creating);
        game.menus = {};
        game.inRoom = true;
        REQUIRE(Frame() == State::Creating);
        game.dressed = true;
        game.refuse = Call::Open;
        REQUIRE(Frame() == State::Creating);
    }
    REQUIRE_FALSE(game.calls.empty());
    REQUIRE(game.refuse == game.calls.back());
    const auto before = game.calls.size();
    CHECK(Frame() == State::Failed);
    CHECK(Frame() == State::Failed);
    REQUIRE(game.calls.size() == before + 1);
    CHECK(game.calls.back() == Call::End);
}

TEST_CASE_METHOD(Creator, "A refused watch or script cannot produce a character",
                 "[join][creation][req:features/session:R2][req:features/session:R6]")
{
    RequestMenu();
    game.menus.raceMenu = true;
    SECTION("Skyrim cannot identify the open menu")
    {
        game.refuse = Call::Watch;
        REQUIRE(Frame() == State::Creating);
        CHECK(Frame(200000) == State::Creating);
        game.menus = {};
    }
    SECTION("Skyrim rejects the Papyrus call")
    {
        REQUIRE(Frame() == State::Creating);
        game.named = true;
        game.menus = {};
        REQUIRE(Frame() == State::Creating);
        game.refuse = Call::Spells;
        REQUIRE(Frame() == State::Creating);
    }
    REQUIRE_FALSE(game.calls.empty());
    REQUIRE(game.refuse == game.calls.back());
    CHECK(Frame() == State::Failed);
    CHECK(game.calls.back() == Call::End);
    CHECK_FALSE(game.spells);
}

TEST_CASE_METHOD(Creator, "A long load leaves a fresh wait for the room on the first safe frame",
                 "[join][creation][req:features/session:R2][req:features/session:R6]")
{
    game.menus.mainMenu = true;
    REQUIRE(run.Start(now));
    REQUIRE(Frame() == State::Creating);
    game.menus = {.loading = true};
    CHECK(Frame(180000) == State::Creating);
    CHECK(game.calls == std::vector{Call::Enter});
    game.menus = {};
    REQUIRE(Frame(180000) == State::Creating);
    SECTION("The room becomes ready")
    {
        game.inRoom = true;
        CHECK(Frame() == State::Creating);
        CHECK(game.calls == std::vector{Call::Enter, Call::Dress});
    }
    SECTION("The player never appears in the room")
    {
        CHECK(Frame(180000) == State::Failed);
        CHECK(game.calls == std::vector{Call::Enter, Call::End});
    }
}

TEST_CASE_METHOD(Creator, "Cancellation drains the dispatched spell call and ignores stale results on retry",
                 "[join][creation][req:features/session:R2][req:features/session:R4]")
{
    RequestSpells();
    const auto previous = game.spells;
    run.Cancel();
    CHECK(Frame() == State::Creating);
    CHECK_FALSE(run.Start(now));
    SECTION("The script returns after the join was refused")
    {
        *previous = true;
        CHECK(Frame() == State::Failed);
    }
    SECTION("The script is still pending at the deadline")
    {
        CHECK(Frame(180000) == State::Failed);
    }
    CHECK(game.calls.back() == Call::End);
    RequestSpells();
    *previous = true;
    CHECK(Frame() == State::Creating);
    *game.spells = true;
    CHECK(Frame() == State::Creating);
    CHECK(Frame(5000) == State::Completed);
}

TEST_CASE_METHOD(Creator, "Script grants restart the quiet window without a progress event",
                 "[join][creation][req:features/session:R2]")
{
    game.startup.perks[10] = 1;
    game.startup.spells = {20};
    BeginSettling();
    CHECK(Frame(4999) == State::Creating);
    SECTION("A script grants a perk")
    {
        game.startup.perks[11] = 1;
    }
    SECTION("Only the rank of an existing perk changes")
    {
        game.startup.perks[10] = 2;
    }
    SECTION("A script grants an ability")
    {
        game.startup.spells.push_back(21);
    }
    SECTION("One ability replaces another")
    {
        game.startup.spells = {21};
    }
    CHECK(Frame() == State::Creating);
    CHECK(Frame(4999) == State::Creating);
    CHECK(Frame() == State::Completed);
}

TEST_CASE_METHOD(Creator, "Silent grants cannot extend the fifteen-second limit",
                 "[join][creation][req:features/session:R2]")
{
    BeginSettling();
    for (uint32_t spell = 1; spell <= 3; ++spell)
    {
        game.startup.spells.push_back(spell);
        CHECK(Frame(4999) == State::Creating);
    }
    game.startup.perks[4] = 1;
    CHECK(Frame(2) == State::Creating);
    game.startup.perks[4] = 2;
    CHECK(Frame() == State::Completed);
    CHECK(game.startupReads == 6);
    game.startup.perks[4] = 3;
    CHECK(Frame() == State::Completed);
    CHECK(game.startupReads == 6);
    CHECK(game.calls == std::vector{Call::Enter, Call::Dress, Call::Open, Call::Watch, Call::Spells, Call::End});
}

TEST_CASE_METHOD(Creator, "Losing the start room stops grant reads and fails at the engine deadline",
                 "[join][creation][req:features/session:R2][req:features/session:R6]")
{
    BeginSettling();
    game.inRoom = false;
    CHECK(Frame(15000) == State::Creating);
    CHECK(game.startupReads == 1);
    CHECK(Frame(165000) == State::Failed);
    CHECK(game.startupReads == 1);
    CHECK(game.calls.back() == Call::End);
}

TEST_CASE_METHOD(Creator, "Quiet progress cannot substitute for a missing race spell callback",
                 "[join][creation][req:features/session:R2][req:features/session:R6]")
{
    RequestSpells();
    CHECK(Frame(15000) == State::Creating);
    CHECK(Frame(165000) == State::Failed);
    CHECK(game.startupReads == 0);
    CHECK(game.calls.back() == Call::End);
}

TEST_CASE_METHOD(Creator, "A late race spell return starts its own wait and a retry takes a fresh baseline",
                 "[join][creation][req:features/session:R2]")
{
    RequestSpells();
    CHECK(Frame(179998) == State::Creating);
    CHECK(game.startupReads == 0);
    *game.spells = true;
    CHECK(Frame() == State::Creating);
    CHECK(Frame(4999) == State::Creating);
    CHECK(Frame() == State::Completed);
    ++game.startup.revision;
    BeginSettling();
    CHECK(Frame(4999) == State::Creating);
    CHECK(Frame() == State::Completed);
}

TEST_CASE_METHOD(Creator, "Even at the quiet window limit creation respects loading and cancellation",
                 "[join][creation][req:features/session:R2][req:features/session:R4]")
{
    BeginSettling();
    game.menus.loading = true;
    ++game.startup.revision;
    CHECK(Frame(180000) == State::Creating);
    CHECK(game.startupReads == 1);
    CHECK(game.calls.back() == Call::Spells);
    SECTION("A delayed safe frame completes the guest despite a further change")
    {
        game.menus = {};
        CHECK(Frame() == State::Completed);
    }
    SECTION("A refused session cannot produce a character")
    {
        run.Cancel();
        CHECK(Frame() == State::Creating);
        game.menus = {};
        CHECK(Frame() == State::Failed);
        CHECK(game.startupReads == 1);
    }
    CHECK(game.calls == std::vector{Call::Enter, Call::Dress, Call::Open, Call::Watch, Call::Spells, Call::End});
}
