#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The host and every recipient parse the same restricted vocabulary. Only these handlers
// turn a command into console lines. A received string is never an engine instruction.
namespace Coop::Dev
{
enum class Kind : uint8_t
{
    Heal,
    God,
    Speed,
    Gravity,
    Shouts,
    Gear,
    LootBox,
    KillMove,
    Reset,
    Spawn,
    KillAll,
};

// /spawn horse: a saddled horse (Skyrim.esm NPC_), the party's as a stable sells one (docs/re/systems/player-mount.md).
constexpr uint32_t kHorse = 0x109E3D;
constexpr uint32_t kPlayerHorseFaction = 0x68D78;
constexpr uint32_t kPlayerFaction = 0xDB1;

struct Command
{
    Kind kind{};
    float value{1.f};            // speed, gravity
    uint32_t count{1};           // spawn, lootbox
    uint32_t form{};             // spawn's NPC or leveled list, gear's set (0 daedric, 1 glass)
    std::optional<bool> on;      // god: on, off, or toggle
    std::optional<uint8_t> odds; // kill move percent; none: the game's own
};

struct Parsed
{
    std::optional<Command> run;
    std::string error; // a usage line when run is empty
};

// The line names a dev command (its first word), valid or not.
[[nodiscard]] bool IsDevCommand(std::string_view aLine) noexcept;
[[nodiscard]] Parsed Parse(std::string_view aLine) noexcept;
[[nodiscard]] std::string Help() noexcept;

// A world command is the host's alone; the others run on every game, each on its own player.
[[nodiscard]] bool IsWorld(Kind aKind) noexcept;
// /spawn horse: placed by DeveloperPort::Horses, no console line (a console placeatme names no new reference).
[[nodiscard]] bool IsPartyHorse(const Command& aCommand) noexcept;

// An actor as the console names it: "player", or its reference id when that starts with a letter (a copy's FF...;
// docs/re/systems/console.md); none for 0 or an id the console takes as a number.
[[nodiscard]] std::optional<std::string> ConsoleName(uint32_t aFormId, uint32_t aPlayerFormId) noexcept;

// Each game's console lines on its own player (/god goes through GodAfter instead).
[[nodiscard]] std::vector<std::string> PlayerLines(const Command& aCommand) noexcept;
// God mode after /god or /reset, from the engine's own (IsInGodMode 40501); none for other commands.
[[nodiscard]] std::optional<bool> GodAfter(const Command& aCommand, bool aNow) noexcept;
// The host's console lines for a world command; aAt is the typer's character as the console names it.
[[nodiscard]] std::vector<std::string> WorldLines(const Command& aCommand, std::string_view aAt) noexcept;

// The kill move conditions with odds set (/killmove): ShouldAttackKill 21744 and IsLastHostileActor 21743.
// aFatal: the game's answer (Actor::WouldAttackKill 38559); aKillable: its checks before the hit (a living victim
// the attacker may kill). With odds any swing at such a victim rolls, fatal or not. aRoll is 0-99.
[[nodiscard]] bool ShouldAttackKill(bool aFatal, bool aKillable, std::optional<uint8_t> aOdds, uint32_t aRoll) noexcept;
[[nodiscard]] bool IsLastHostileActor(bool aLast, std::optional<uint8_t> aOdds) noexcept;
} // namespace Coop::Dev
