#include <catch2/catch.hpp>

#include <world/ConsoleCommandRules.h>

#include <array>

TEST_CASE("ConsoleCommandRules: target prefix stripping", "[console-commands]")
{
    CHECK(StripConsoleTargetPrefix("player.placeatme 64B33 1") == "placeatme 64B33 1");
    CHECK(StripConsoleTargetPrefix("  C2CE8.disable  ") == "disable");
    CHECK(StripConsoleTargetPrefix("set TimesAsked to 5") == "set TimesAsked to 5");
    CHECK(StripConsoleTargetPrefix("setstage MQ101 10") == "setstage MQ101 10");
}

TEST_CASE("ConsoleCommandRules: guest routing classification", "[console-commands]")
{
    SECTION("spawn commands and local player target")
    {
        CHECK(ClassifyConsoleCommand(0x1025, "PlaceAtMe", true, false, true) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x11D0, "PlaceLeveledActorAtMe", false, false, true) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x11D0, "PlaceLeveledActorAtMe", false, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x1002, "AddItem", true, false, true) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x1057, "Drop", true, false, true) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x1003, "RemoveItem", true, false, true) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x100F, "SetActorValue", true, false, true) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x1036, "MoveTo", true, false, true) == ConsoleRoute::kLocal);
    }

    SECTION("non-player reference target")
    {
        CHECK(ClassifyConsoleCommand(0x1022, "Disable", true, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x1021, "Enable", true, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x1030, "Lock", true, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x1031, "Unlock", true, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x1008, "SetPos", true, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x108B, "Kill", true, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x1002, "AddItem", true, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x1045, "GetLocked", true, true, false) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x1007, "GetPos", true, false, false) == ConsoleRoute::kLocal);
    }

    SECTION("non-reference script functions (>= 0x1000) vs console/debug table (< 0x1000)")
    {
        CHECK(ClassifyConsoleCommand(0x1039, "SetStage", false, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x1039, "SetStage", false, false, true) == ConsoleRoute::kHost);
        // SetStage (22151) on this game's own quest changes its instance (client-beast-form-stays-client).
        CHECK(ClassifyConsoleCommand(0x1039, "SetStage", false, false, false, false, true) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x112D, "ForceWeather", false, false, true) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x113F, "KillAllActors", false, false, true) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x10DA, "ShowRaceMenu", false, false, true) == ConsoleRoute::kLocal);
        // TeachWord, UnlockWord: their handlers change this game's player's words (TESForm::SetPlayerKnows, 40630).
        CHECK(ClassifyConsoleCommand(0x1246, "TeachWord", false, false, false, true) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x1245, "UnlockWord", false, false, false, true) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x1246, "TeachWord", false, false, false, false) == ConsoleRoute::kHost);
        // On a reference that is not this game's player, a progression change stays the host's.
        CHECK(ClassifyConsoleCommand(0x1176, "AddPerk", true, false, false, true) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x013F, "ToggleGodMode", false, false, false) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x0127, "CenterOnCell", false, false, true) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x013E, "SetCameraFOV", false, false, false) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x01A3, "ShowInventory", false, false, false) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x011F, "PickRefByID", false, false, false) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x01EF, "ToggleControlsDriven", true, false, false) == ConsoleRoute::kLocal);
    }

    SECTION("the engine's PC commands act on this game's player; its faction ones are the party's crime")
    {
        CHECK(ClassifyConsoleCommand(0x1137, "ModPCMiscStat", false, false, false) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x1100, "AdvancePCSkill", false, false, false) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x1100, "WakeUpPC", false, false, false) == ConsoleRoute::kLocal);
        // AdvancePCLevel (22327, `player.advlevel`): party-shows-levels' guest level-up, at the host before the PC rule.
        CHECK(ClassifyConsoleCommand(0x1100, "AdvancePCLevel", false, false, false) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand(0x1100, "SetPCExpelled", false, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x1100, "SetPCFactionMurder", false, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand(0x1100, "SetNPCRadio", false, false, false) == ConsoleRoute::kHost);
    }
}

TEST_CASE("ConsoleCommandRules: a guest's line on its own quest", "[console-commands]")
{
    constexpr uint32_t cOwnQuest = 0x2BA16, cOwnGlobal = 0xED06C, cShared = 0x3F2D5;
    const auto cIsOwnQuest = [](uint32_t aForm) { return aForm == cOwnQuest; };
    const auto cIsOwnGlobal = [](uint32_t aForm) { return aForm == cOwnGlobal; };
    // setstage 2BA16 100 (SetStage 22151): its quest param.
    CHECK(NamesOwnQuest(0x1039, 0, std::array{cOwnQuest}, cIsOwnQuest, cIsOwnGlobal));
    CHECK_FALSE(NamesOwnQuest(0x1039, 0, std::array{cShared}, cIsOwnQuest, cIsOwnGlobal));
    // A 'set' goes by its destination: an own global read on the right writes a shared one.
    CHECK(NamesOwnQuest(0x15, cOwnGlobal, std::array{cOwnGlobal}, cIsOwnQuest, cIsOwnGlobal));
    CHECK_FALSE(NamesOwnQuest(0x15, cShared, std::array{cShared, cOwnGlobal}, cIsOwnQuest, cIsOwnGlobal));
    CHECK_FALSE(NamesOwnQuest(0x15, 0, std::array{cOwnGlobal}, cIsOwnQuest, cIsOwnGlobal));
}
