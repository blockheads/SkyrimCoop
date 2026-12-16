#include <tools/rules/Developer.h>
#include <tools/KillMoveRolls.h>
#include <tools/rules/Chat.h>
#include <world/rules/Console.h>
#include <algorithm>
#include <catch2/catch.hpp>

using namespace Coop::Dev;

namespace
{
bool Has(const std::vector<std::string>& acLines, std::string_view aLine)
{
    return std::ranges::find(acLines, aLine) != acLines.end();
}
} // namespace

TEST_CASE("Dev commands: the chat's lines that name one, valid or not", "[dev-commands]")
{
    CHECK(IsDevCommand("/heal"));
    CHECK_FALSE(Parse("/heal;reset").run);
    CHECK(IsDevCommand("/spawn"));
    CHECK(IsDevCommand("/spawn unicorn 3"));
    CHECK(IsDevCommand("/dev"));
    CHECK_FALSE(IsDevCommand("/tpa"));
    CHECK_FALSE(IsDevCommand("/bug the wolf froze"));
    CHECK_FALSE(IsDevCommand("heal"));
    CHECK_FALSE(IsDevCommand("/healing"));
}

TEST_CASE("Dev commands: a bad argument gives the command's usage, nothing to run", "[dev-commands]")
{
    for (const char* cpLine :
         {"/spawn", "/spawn unicorn", "/spawn wolf 0", "/spawn wolf 21", "/spawn wolf 2 3", "/speed", "/speed 11",
          "/speed fast", "/gravity 0", "/gravity 3.5", "/god maybe", "/killmove", "/killmove 101", "/killmove -1",
          "/lootbox 11", "/gear iron", "/heal now", "/spawn wolf 2;reset", "/spawn wolf 2\nreset"})
    {
        const auto cParsed = Parse(cpLine);
        INFO(cpLine);
        CHECK_FALSE(cParsed.run);
        CHECK(cParsed.error.starts_with("Use /"));
    }
}

TEST_CASE("Dev commands: a world command is the host's; every player command runs on each player", "[dev-commands]")
{
    const auto cSpawn = Parse("/spawn  wolf 3").run;
    REQUIRE(cSpawn);
    CHECK(IsWorld(cSpawn->kind));
    CHECK(WorldLines(*cSpawn, "FF000801") == std::vector<std::string>{"FF000801.placeatme B83C2 3"});
    CHECK(WorldLines(*Parse("/spawn dragon").run, "player") == std::vector<std::string>{"player.placeatme 5EACF 1"});
    CHECK(Coop::ParseCommand("/weather storm").weather == 0xC8220);
    CHECK(IsWorld(Parse("/killall").run->kind));
    CHECK(Coop::ParseCommand("/leash").action == Coop::ChatAction::Leash);
    CHECK(Coop::ParseCommand("/leash off").leash == false);
    CHECK(Coop::ParseCommand("/leash off now").action == Coop::ChatAction::Notify);
    CHECK(PlayerLines(*cSpawn).empty());
    // A horse is the bridge's to place, the party's: no console line.
    const auto cHorses = Parse("/spawn horse 2").run;
    REQUIRE(cHorses);
    CHECK(IsWorld(cHorses->kind));
    CHECK(IsPartyHorse(*cHorses));
    CHECK(cHorses->count == 2);
    CHECK(WorldLines(*cHorses, "player").empty());
    CHECK_FALSE(IsPartyHorse(*cSpawn));

    for (const char* cpLine :
         {"/heal", "/god", "/speed 2", "/gravity 0.5", "/shouts", "/gear", "/lootbox", "/killmove 50", "/reset"})
    {
        INFO(cpLine);
        const auto cCommand = Parse(cpLine).run;
        REQUIRE(cCommand);
        CHECK_FALSE(IsWorld(cCommand->kind));
        CHECK(WorldLines(*cCommand, "player").empty());
    }
}

TEST_CASE("Only the host rolls the leveled spawn lists in Skyrim's console",
          "[dev-commands][console][req:features/tools:R6]")
{
    for (const auto* line : {"/spawn wolf", "/spawn bandit", "/spawn draugr", "/spawn sabrecat", "/spawn giant",
                             "/spawn dragon 8"})
    {
        INFO(line);
        const auto command = Parse(line).run;
        REQUIRE(command);
        const auto lines = WorldLines(*command, "player");
        REQUIRE(lines.size() == 1);
        const auto edit = Coop::ConsoleEdit("PlaceAtMe", lines.front(), 0x14);
        REQUIRE(edit);
        CHECK(edit->op == Coop::WorldOp::Place);
        CHECK(edit->form == command->form);
        CHECK(edit->count == command->count);
    }
    for (const auto* line : {"player.placeatme 23ABA 1", "player.placeatme 64B33 2"})
    {
        const auto edit = Coop::ConsoleEdit("PlaceAtMe", line, 0x14);
        REQUIRE(edit);
        CHECK(edit->op == Coop::WorldOp::Place);
    }
    CHECK(Coop::NativePlacement(true, true));
    CHECK_FALSE(Coop::NativePlacement(false, true));
    CHECK_FALSE(Coop::NativePlacement(true, false));
    CHECK_FALSE(Coop::NativePlacement(false, false));
    CHECK_FALSE(Coop::ConsoleEdit("PlaceAtMe", "FF000801.placeatme B83C2 2", 0xff000801));
}

TEST_CASE("Dev commands: each game's console lines on its own player", "[dev-commands]")
{
    const auto cHeal = PlayerLines(*Parse("/heal").run);
    CHECK(cHeal == std::vector<std::string>{"player.restoreav health 100000", "player.restoreav magicka 100000",
                                            "player.restoreav stamina 100000"});

    const auto cSpeed = PlayerLines(*Parse("/speed 2.5").run);
    CHECK(cSpeed.front() == "player.setav speedmult 250.000");
    CHECK(Has(cSpeed, "player.modav carryweight 1"));

    // Gravity scales falling (the INI's 1.35) and the jump to the height that gravity gives (fJumpHeightMin 76).
    const auto cGravity = PlayerLines(*Parse("/gravity 0.5").run);
    CHECK(cGravity == std::vector<std::string>{"setini \"fInAirFallingCharGravityMult:Havok\" 0.675",
                                               "setgs fJumpHeightMin 152.000"});

    const auto cShouts = PlayerLines(*Parse("/shouts").run);
    CHECK(cShouts.size() == 20 * 7 + 1);
    CHECK(Has(cShouts, "player.addshout 13E07"));
    CHECK(Has(cShouts, "player.teachword 13E22"));
    CHECK(Has(cShouts, "player.unlockword 5FB97"));
    CHECK(cShouts.back() == "player.setav shoutrecoverymult 0");

    const auto cGlass = PlayerLines(*Parse("/gear glass").run);
    CHECK(Has(cGlass, "player.additem 139BE 50"));
    CHECK(Has(cGlass, "player.equipitem 139A5"));
    CHECK(PlayerLines(*Parse("/lootbox 3").run) == std::vector<std::string>{"player.additem E88 3"});
    CHECK(PlayerLines(*Parse("/killmove 100").run).empty());
}

TEST_CASE("Dev commands: god follows the engine's own; reset turns everything back whatever set it", "[dev-commands]")
{
    // The engine's god mode may be on already (the console's tgm, a harness, a game swapped in).
    CHECK(GodAfter(*Parse("/god").run, false) == true);
    CHECK(GodAfter(*Parse("/god").run, true) == false);
    CHECK(GodAfter(*Parse("/god on").run, true) == true);
    CHECK(GodAfter(*Parse("/god off").run, true) == false);
    CHECK(GodAfter(*Parse("/god off").run, false) == false);
    CHECK(GodAfter(*Parse("/reset").run, true) == false);
    CHECK_FALSE(GodAfter(*Parse("/heal").run, true));
    CHECK(PlayerLines(*Parse("/god").run).empty());

    const auto cReset = PlayerLines(*Parse("/reset").run);
    CHECK(cReset == std::vector<std::string>{
                        "player.setav speedmult 100.000", "player.modav carryweight 1", "player.modav carryweight -1",
                        "setini \"fInAirFallingCharGravityMult:Havok\" 1.350", "setgs fJumpHeightMin 76.000"});
}

TEST_CASE("Dev commands: one kill move roll per attacker and target a second, whatever is asked between",
          "[dev-commands][kill-move]")
{
    KillMoveRolls rolls;
    uint32_t draws = 0;
    const auto cDraw = [&] { return 10 * ++draws; };
    CHECK(rolls.Roll(1, 2, 0, cDraw) == 10);   // A
    CHECK(rolls.Roll(3, 4, 100, cDraw) == 20); // B
    CHECK(rolls.Roll(1, 2, 200, cDraw) == 10); // A again: its own roll
    CHECK(rolls.Roll(3, 4, 900, cDraw) == 20);
    CHECK(draws == 2);
    // A second after its roll, A rolls again.
    CHECK(rolls.Roll(1, 2, 1000, cDraw) == 30);
    CHECK(draws == 3);
}

TEST_CASE("Dev commands: kill move odds answer the two conditions; none leaves the game's own",
          "[dev-commands][kill-move]")
{
    const auto cOdds = Parse("/killmove 30").run;
    REQUIRE(cOdds);
    CHECK(cOdds->odds == std::optional<uint8_t>(30));
    CHECK_FALSE(Parse("/killmove default").run->odds);

    // The game's own: a fatal hit on the last enemy.
    CHECK(ShouldAttackKill(true, true, std::nullopt, 99));
    CHECK_FALSE(ShouldAttackKill(false, true, std::nullopt, 0));
    CHECK_FALSE(IsLastHostileActor(false, std::nullopt));
    // odds: any swing at a victim the attacker may kill whose roll is under them, fatal or not, on any enemy.
    CHECK(ShouldAttackKill(false, true, 100, 99)); // /killmove 100: every swing, not only the killing blow
    CHECK(ShouldAttackKill(false, true, 30, 29));
    CHECK_FALSE(ShouldAttackKill(true, true, 30, 30));
    CHECK_FALSE(ShouldAttackKill(true, true, 0, 0));
    CHECK_FALSE(ShouldAttackKill(true, false, 100, 0)); // essential, dead, or not the attacker's to kill
    CHECK(IsLastHostileActor(false, 30));
}

TEST_CASE("Dev commands: the console names this game's player and a copy; not an id it reads as a number",
          "[dev-commands]")
{
    CHECK(ConsoleName(0x14, 0x14) == "player");
    CHECK(ConsoleName(0xFF000801, 0x14) == "FF000801");
    CHECK_FALSE(ConsoleName(0x0001A695, 0x14));
    CHECK_FALSE(ConsoleName(0, 0x14));
}
