#include <catch2/catch.hpp>
#include <join/CreationRun.h>
#include <join/rules/Creation.h>

using namespace Coop;
using Step = CreationStep;

TEST_CASE("A new guest enters from the main menu, including after leaving a running game",
          "[join][creation][req:features/session:R2]")
{
    CreationFacts facts{.available = true};
    CHECK(DecideCreation(Step::Begin, facts) == Step::ReturnToMenu);
    CHECK(DecideCreation(Step::ReturnToMenu, facts) == Step::ReturnToMenu);

    facts.mainMenu = facts.loading = true;
    CHECK(DecideCreation(Step::Begin, facts) == Step::Begin);
    CHECK(DecideCreation(Step::ReturnToMenu, facts) == Step::ReturnToMenu);
    facts.loading = false;
    CHECK(DecideCreation(Step::Begin, facts) == Step::EnterRoom);
    CHECK(DecideCreation(Step::ReturnToMenu, facts) == Step::EnterRoom);

    facts.available = false;
    CHECK(DecideCreation(Step::Begin, facts) == Step::Failed);
    CHECK(DecideCreation(Step::ReturnToMenu, facts) == Step::Failed);
    facts.mainMenu = false;
    CHECK(DecideCreation(Step::Begin, facts) == Step::Failed);
}

TEST_CASE("Dress the guest once in the loaded room and wait for the actual creator",
          "[join][creation][req:features/session:R2]")
{
    CreationFacts facts{.available = true, .mainMenu = true, .inRoom = true};
    CHECK(DecideCreation(Step::EnterRoom, facts) == Step::EnterRoom);
    facts.mainMenu = false;
    facts.loading = true;
    CHECK(DecideCreation(Step::EnterRoom, facts) == Step::EnterRoom);
    facts.loading = facts.inRoom = false;
    CHECK(DecideCreation(Step::EnterRoom, facts) == Step::EnterRoom);
    facts.inRoom = true;
    CHECK(DecideCreation(Step::EnterRoom, facts) == Step::Dress);
    CHECK(DecideCreation(Step::Dress, facts) == Step::Dress);
    facts.dressed = true;
    CHECK(DecideCreation(Step::Dress, facts) == Step::OpenMenu);
    CHECK(DecideCreation(Step::OpenMenu, facts) == Step::OpenMenu);
    facts.named = true;
    CHECK(DecideCreation(Step::OpenMenu, facts) == Step::OpenMenu);
    facts.raceMenu = true;
    CHECK(DecideCreation(Step::OpenMenu, facts) == Step::Customize);
}

TEST_CASE("Only a confirmed name and closed creator and naming dialogs can lead to race spells",
          "[join][creation][req:features/session:R2]")
{
    CreationFacts facts{.inRoom = true, .raceMenu = true, .expired = true};
    CHECK(DecideCreation(Step::Customize, facts) == Step::Customize);
    facts.expired = false;
    facts.raceMenu = false;
    facts.naming = true;
    CHECK(DecideCreation(Step::Customize, facts) == Step::Customize);
    facts.naming = false;
    CHECK(DecideCreation(Step::Customize, facts) == Step::Failed);

    facts.named = facts.raceMenu = true;
    CHECK(DecideCreation(Step::Customize, facts) == Step::Customize);
    facts.raceMenu = false;
    facts.naming = true;
    CHECK(DecideCreation(Step::Customize, facts) == Step::Customize);
    facts.naming = false;
    CHECK(DecideCreation(Step::Customize, facts) == Step::Finalize);
    facts.inRoom = false;
    CHECK(DecideCreation(Step::Finalize, facts) == Step::Finalize);
    facts.inRoom = true;
    CHECK(DecideCreation(Step::Finalize, facts) == Step::AddRaceSpells);
    CHECK(DecideCreation(Step::AddRaceSpells, facts) == Step::AddRaceSpells);
    facts.spellsGiven = true;
    CHECK(DecideCreation(Step::AddRaceSpells, facts) == Step::Complete);
    CHECK(DecideCreation(Step::Complete, {}) == Step::Complete);
}

TEST_CASE("A refused operation or an expired engine wait never reports a new character",
          "[join][creation][req:features/session:R2]")
{
    for (const auto step :
         {Step::ReturnToMenu, Step::EnterRoom, Step::Dress, Step::OpenMenu, Step::Finalize, Step::AddRaceSpells})
    {
        CHECK(DecideCreation(step, {.expired = true}) == Step::Failed);
        CHECK(DecideCreation(step, {.refused = true}) == Step::Failed);
    }
    CHECK(DecideCreation(Step::Customize, {.raceMenu = true, .refused = true}) == Step::Failed);
    CHECK(DecideCreation(Step::AddRaceSpells, {.mainMenu = true, .spellsGiven = true}) == Step::Failed);
    CHECK(DecideCreation(Step::AddRaceSpells, {.inRoom = true, .spellsGiven = true, .refused = true}) == Step::Failed);
    CHECK(DecideCreation(Step::Failed, {.inRoom = true, .spellsGiven = true}) == Step::Failed);
}

TEST_CASE("A creation request runs once per step and cannot resume after refusal or cancellation",
          "[join][creation][req:features/session:R2]")
{
    CreationRun run;
    REQUIRE(run.Start(10));
    REQUIRE(run.Advance(11, {.available = true}));
    CHECK(run.Step() == Step::ReturnToMenu);
    CHECK_FALSE(run.Start(12));
    CHECK_FALSE(run.Advance(13, {.available = true}));
    SECTION("The engine refused the fade")
    {
        CHECK(run.Advance(14, {.refused = true}));
    }
    SECTION("The join ended before the room finished loading")
    {
        REQUIRE(run.Advance(14, {.available = true, .mainMenu = true}));
        REQUIRE(run.Step() == Step::EnterRoom);
        CHECK(run.Cancel());
    }
    SECTION("The menu never appeared")
    {
        CHECK(run.Advance(180011, {.loading = true}));
    }
    CHECK(run.Status() == CreationRun::State::Failed);
    CHECK_FALSE(run.Cancel());
    CHECK_FALSE(run.Advance(200000, {.inRoom = true, .named = true, .spellsGiven = true}));
    REQUIRE(run.Start(200001));
    CHECK(run.Step() == Step::Begin);
}

TEST_CASE("The race menu and name can take as long as needed before a fresh wait for race spells",
          "[join][creation][req:features/session:R2][req:features/session:E10]")
{
    CreationRun run;
    REQUIRE(run.Start(0));
    REQUIRE(run.Advance(1, {.available = true, .mainMenu = true}));
    REQUIRE(run.Advance(2, {.inRoom = true}));
    CHECK_FALSE(run.Advance(3, {.inRoom = true}));
    REQUIRE(run.Advance(4, {.inRoom = true, .dressed = true}));
    REQUIRE(run.Step() == Step::OpenMenu);
    REQUIRE(run.Advance(200000, {.raceMenu = true}));
    REQUIRE(run.Step() == Step::Customize);
    CHECK_FALSE(run.Advance(400000, {.raceMenu = true}));
    CHECK_FALSE(run.Advance(600000, {.naming = true, .named = true}));
    REQUIRE(run.Advance(800000, {.inRoom = true, .named = true}));
    REQUIRE(run.Step() == Step::Finalize);
    REQUIRE(run.Advance(800001, {.inRoom = true}));
    REQUIRE(run.Step() == Step::AddRaceSpells);
    CHECK_FALSE(run.Advance(800002, {.inRoom = true}));
    CHECK(run.Status() == CreationRun::State::Creating);
    SECTION("A missing Papyrus return times out")
    {
        CHECK(run.Advance(980001, {.inRoom = true}));
        CHECK(run.Status() == CreationRun::State::Failed);
    }
    SECTION("A late script return after cancellation cannot finish the join")
    {
        REQUIRE(run.Cancel());
        CHECK_FALSE(run.Advance(800003, {.inRoom = true, .spellsGiven = true}));
        CHECK(run.Status() == CreationRun::State::Failed);
    }
    SECTION("Only one frame reports the transition to complete")
    {
        CHECK(run.Advance(800003, {.inRoom = true, .spellsGiven = true}));
        CHECK_FALSE(run.Advance(800004, {}));
        CHECK(run.Status() == CreationRun::State::Completed);
    }
}
