#include <catch2/catch.hpp>
#include <join/rules/Creation.h>

using namespace Coop;
using Step = CreationStep;

TEST_CASE("A new guest enters from the main menu, including after leaving a running game",
          "[join][creation][req:features/session:R2]")
{
    CreationFacts facts{.available = true};
    CHECK(DecideCreation(Step::Begin, facts) == Step::ReturnToMenu);
    CHECK(DecideCreation(Step::ReturnToMenu, facts) == Step::ReturnToMenu);

    facts.menus.mainMenu = facts.menus.loading = true;
    CHECK(DecideCreation(Step::Begin, facts) == Step::Begin);
    CHECK(DecideCreation(Step::ReturnToMenu, facts) == Step::ReturnToMenu);
    facts.menus.loading = false;
    CHECK(DecideCreation(Step::Begin, facts) == Step::EnterRoom);
    CHECK(DecideCreation(Step::ReturnToMenu, facts) == Step::EnterRoom);

    facts.available = false;
    CHECK(DecideCreation(Step::Begin, facts) == Step::Failed);
    CHECK(DecideCreation(Step::ReturnToMenu, facts) == Step::Failed);
    facts.menus.mainMenu = false;
    CHECK(DecideCreation(Step::Begin, facts) == Step::Failed);
}

TEST_CASE("Dress the guest once in the loaded room and wait for the actual creator",
          "[join][creation][req:features/session:R2]")
{
    CreationFacts facts{.menus = {.mainMenu = true}, .inRoom = true};
    CHECK(DecideCreation(Step::EnterRoom, facts) == Step::EnterRoom);
    facts.menus.mainMenu = false;
    facts.menus.loading = true;
    CHECK(DecideCreation(Step::EnterRoom, facts) == Step::EnterRoom);
    facts.menus.loading = facts.inRoom = false;
    CHECK(DecideCreation(Step::EnterRoom, facts) == Step::EnterRoom);
    facts.inRoom = true;
    CHECK(DecideCreation(Step::EnterRoom, facts) == Step::Dress);
    CHECK(DecideCreation(Step::Dress, facts) == Step::Dress);
    facts.dressed = true;
    CHECK(DecideCreation(Step::Dress, facts) == Step::OpenMenu);
    CHECK(DecideCreation(Step::OpenMenu, facts) == Step::OpenMenu);
    facts.named = true;
    CHECK(DecideCreation(Step::OpenMenu, facts) == Step::OpenMenu);
    facts.menus.raceMenu = facts.expired = true;
    CHECK(DecideCreation(Step::OpenMenu, facts) == Step::Customize);
}

TEST_CASE("Only a confirmed name and closed creator and naming dialogs can lead to race spells",
          "[join][creation][req:features/session:R2]")
{
    CreationFacts facts{.menus = {.raceMenu = true}, .inRoom = true, .expired = true};
    CHECK(DecideCreation(Step::Customize, facts) == Step::Customize);
    facts.menus.raceMenu = false;
    facts.menus.naming = true;
    CHECK(DecideCreation(Step::Customize, facts) == Step::Customize);
    facts.menus.naming = false;
    CHECK(DecideCreation(Step::Customize, facts) == Step::Failed);

    facts.named = facts.menus.raceMenu = true;
    CHECK(DecideCreation(Step::Customize, facts) == Step::Customize);
    facts.menus.raceMenu = false;
    facts.menus.naming = true;
    CHECK(DecideCreation(Step::Customize, facts) == Step::Customize);
    facts.menus.naming = false;
    CHECK(DecideCreation(Step::Customize, facts) == Step::Finalize);
    facts.expired = false;
    facts.inRoom = false;
    CHECK(DecideCreation(Step::Finalize, facts) == Step::Finalize);
    facts.inRoom = true;
    CHECK(DecideCreation(Step::Finalize, facts) == Step::AddRaceSpells);
    CHECK(DecideCreation(Step::AddRaceSpells, facts) == Step::AddRaceSpells);
}

TEST_CASE("Only the race spell return in the start room begins the quiet window",
          "[join][creation][req:features/session:R2][req:features/session:E10]")
{
    CreationFacts facts{.spellsGiven = true};
    CHECK(DecideCreation(Step::AddRaceSpells, facts) == Step::AddRaceSpells);
    facts.inRoom = true;
    CHECK(DecideCreation(Step::AddRaceSpells, facts) == Step::Settle);
    facts.spellsGiven = false;
    CHECK(DecideCreation(Step::AddRaceSpells, facts) == Step::AddRaceSpells);
    facts.expired = true;
    CHECK(DecideCreation(Step::AddRaceSpells, facts) == Step::Failed);
}

TEST_CASE("Creation completes after five quiet seconds or fifteen seconds of continuing changes",
          "[join][creation][req:features/session:R2]")
{
    CreationFacts facts{.inRoom = true, .settlingMs = 9000, .quietMs = 4999};
    CHECK(DecideCreation(Step::Settle, facts) == Step::Settle);
    ++facts.quietMs;
    CHECK(DecideCreation(Step::Settle, facts) == Step::Complete);
    facts.quietMs = 0;
    facts.settlingMs = 14999;
    CHECK(DecideCreation(Step::Settle, facts) == Step::Settle);
    ++facts.settlingMs;
    CHECK(DecideCreation(Step::Settle, facts) == Step::Complete);

    facts.menus = {.loading = true};
    CHECK(DecideCreation(Step::Settle, facts) == Step::Settle);
    facts.menus = {.naming = true};
    CHECK(DecideCreation(Step::Settle, facts) == Step::Settle);
    facts.menus = {.mainMenu = true};
    CHECK(DecideCreation(Step::Settle, facts) == Step::Failed);
    facts.menus = {};
    facts.inRoom = false;
    CHECK(DecideCreation(Step::Settle, facts) == Step::Settle);
    facts.expired = true;
    CHECK(DecideCreation(Step::Settle, facts) == Step::Failed);
    facts.inRoom = true;
    CHECK(DecideCreation(Step::Settle, facts) == Step::Complete);
    facts.cancelled = true;
    CHECK(DecideCreation(Step::Settle, facts) == Step::Failed);
}

TEST_CASE("Cancellation waits for already submitted native requests and never resumes creation",
          "[join][creation][req:features/session:R2][req:features/session:R4]")
{
    CreationFacts facts{.cancelled = true};
    CHECK(DecideCreation(Step::Begin, facts) == Step::Failed);
    facts.menus.naming = true;
    CHECK(DecideCreation(Step::ReturnToMenu, facts) == Step::ReturnToMenu);
    CHECK(DecideCreation(Step::OpenMenu, facts) == Step::OpenMenu);
    facts.menus.naming = false;
    facts.menus.mainMenu = true;
    CHECK(DecideCreation(Step::ReturnToMenu, facts) == Step::Failed);
    CHECK(DecideCreation(Step::EnterRoom, facts) == Step::EnterRoom);
    facts.menus.mainMenu = false;
    facts.inRoom = true;
    CHECK(DecideCreation(Step::EnterRoom, facts) == Step::Failed);
    CHECK(DecideCreation(Step::Dress, facts) == Step::Dress);
    facts.dressed = true;
    CHECK(DecideCreation(Step::Dress, facts) == Step::Failed);
    CHECK(DecideCreation(Step::OpenMenu, facts) == Step::OpenMenu);
    facts.menus.raceMenu = true;
    CHECK(DecideCreation(Step::OpenMenu, facts) == Step::Closing);
    CHECK(DecideCreation(Step::Customize, facts) == Step::Closing);
    facts.menus = {.naming = true};
    CHECK(DecideCreation(Step::Closing, facts) == Step::Closing);
    facts.menus = {};
    CHECK(DecideCreation(Step::Closing, facts) == Step::Failed);
    CHECK(DecideCreation(Step::AddRaceSpells, facts) == Step::AddRaceSpells);
    facts.spellsGiven = true;
    CHECK(DecideCreation(Step::AddRaceSpells, facts) == Step::Failed);
}

TEST_CASE("A delayed first frame accepts a completed load and expires a request that never started",
          "[join][creation][load][req:features/session:R6]")
{
    CreationFacts facts{.available = true, .expired = true};
    CHECK(DecideCreation(Step::ReturnToMenu, facts) == Step::Failed);
    facts.menus.mainMenu = true;
    CHECK(DecideCreation(Step::ReturnToMenu, facts) == Step::EnterRoom);
    CHECK(DecideCreation(Step::EnterRoom, facts) == Step::Failed);
    facts.menus.mainMenu = false;
    facts.inRoom = true;
    CHECK(DecideCreation(Step::EnterRoom, facts) == Step::Dress);
    facts.cancelled = true;
    CHECK(DecideCreation(Step::EnterRoom, facts) == Step::Failed);
}

TEST_CASE("A deadline cannot run cleanup during loading or revive a finished attempt",
          "[join][creation][req:features/session:R2]")
{
    for (const auto step :
         {Step::ReturnToMenu, Step::EnterRoom, Step::Dress, Step::OpenMenu, Step::Finalize, Step::AddRaceSpells})
    {
        CHECK(DecideCreation(step, {.menus = {.loading = true}, .expired = true}) == step);
        CHECK(DecideCreation(step, {.expired = true}) == Step::Failed);
    }
    CHECK(DecideCreation(Step::AddRaceSpells, {.menus = {.mainMenu = true}, .spellsGiven = true}) == Step::Failed);
    CHECK(DecideCreation(Step::Failed, {.inRoom = true, .spellsGiven = true}) == Step::Failed);
    CHECK(DecideCreation(Step::Complete, {.cancelled = true}) == Step::Complete);
}
