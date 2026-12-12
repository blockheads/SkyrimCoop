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
