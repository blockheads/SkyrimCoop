#include <catch2/catch.hpp>

#include <world/ConsoleCommandRules.h>

TEST_CASE("ConsoleCommandRules: target prefix stripping", "[console-commands]")
{
    CHECK(StripConsoleTargetPrefix("player.placeatme 64B33 1") == "placeatme 64B33 1");
    CHECK(StripConsoleTargetPrefix("  C2CE8.disable  ") == "disable");
    CHECK(StripConsoleTargetPrefix("set TimesAsked to 5") == "set TimesAsked to 5");
    CHECK(StripConsoleTargetPrefix("setstage MQ101 10") == "setstage MQ101 10");
}

TEST_CASE("ConsoleCommandRules: guest routing classification", "[console-commands]")
{
    SECTION("local player target")
    {
        CHECK(ClassifyConsoleCommand("PlaceAtMe", true, false, true) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand("PlaceLeveledActorAtMe", true, false, true) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand("AddItem", true, false, true) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand("Drop", true, false, true) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand("RemoveItem", true, false, true) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand("SetActorValue", true, false, true) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand("MoveTo", true, false, true) == ConsoleRoute::kLocal);
    }

    SECTION("non-player reference target")
    {
        CHECK(ClassifyConsoleCommand("Disable", true, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand("Enable", true, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand("Lock", true, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand("Unlock", true, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand("SetPosition", true, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand("Kill", true, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand("AddItem", true, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand("GetLocked", true, true, false) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand("GetPos", true, false, false) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand("ShowInventory", true, false, false) == ConsoleRoute::kLocal);
    }

    SECTION("non-reference global commands stay host-routed even with player selected")
    {
        CHECK(ClassifyConsoleCommand("SetStage", false, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand("SetStage", false, false, true) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand("ForceWeather", false, false, true) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand("fw", false, false, false) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand("KillAll", false, false, true) == ConsoleRoute::kHost);
        CHECK(ClassifyConsoleCommand("ToggleGodMode", false, false, false) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand("CenterOnCell", false, false, true) == ConsoleRoute::kLocal);
        CHECK(ClassifyConsoleCommand("FOV", false, false, false) == ConsoleRoute::kLocal);
    }
}

TEST_CASE("ConsoleCommandRules: host-side command policy", "[console-commands]")
{
    CHECK(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kSenderPlayer, "placeatme 64B33 1"));
    CHECK(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kSenderPlayer, "placeleveledactoratme A2C8E 1"));
    CHECK_FALSE(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kSenderPlayer, "kill"));
    CHECK_FALSE(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kSenderPlayer, "placeatme"));

    CHECK(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kWorldObject, "disable"));
    CHECK(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kHostNpc, "kill"));
    CHECK_FALSE(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kWorldObject, "getlocked"));
    CHECK_FALSE(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kWorldObject, "disable; qqq"));
    CHECK_FALSE(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kWorldObject, "14.kill"));

    CHECK(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kNone, "setstage MQ101 10"));
    CHECK(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kNone, "set TimesAsked to 5"));
    CHECK_FALSE(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kNone, "qqq"));
    CHECK_FALSE(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kNone, "bat myscript"));
    CHECK_FALSE(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kNone, "save test"));
    CHECK_FALSE(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kNone, "set"));
    CHECK_FALSE(IsAllowedHostConsoleCommand(HostConsoleTargetKind::kNone, "disable"));
}
