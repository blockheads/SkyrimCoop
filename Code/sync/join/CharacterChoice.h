#pragma once

#include <core/JoinStatus.h>
#include <Structs/CharacterSummary.h>

#include <string_view>
#include <vector>

struct PlayerRecord;

// A join's character picker (JoinService::Choose; docs/re/systems/save-game.md, "As built"). No engine.
namespace CharacterChoice
{
// The picker's rows: this player's characters, each once by id (the ones this machine keeps, the newest first, then
// the host's save's others), the joining game's own character (apBrought) unless listed, then at the main menu a new
// one; no new or brought one once the host's save keeps the most for this player.
[[nodiscard]] std::vector<CharacterOption> Options(const std::vector<CharacterSummary>& acKept, const std::vector<PlayerRecord>& acMine,
                                                   const PlayerRecord* apBrought, bool aAtMainMenu) noexcept;

// The copy of a character that joins: the host's save's when it keeps it and this machine last played it in this
// world (one timeline: a host's load rolls it back), else this machine's (played elsewhere since, or new here).
[[nodiscard]] const PlayerRecord* Applies(const PlayerRecord* apKept, const PlayerRecord* apMine, std::string_view aWorld) noexcept;
} // namespace CharacterChoice
