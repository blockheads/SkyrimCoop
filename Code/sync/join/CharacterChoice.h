#pragma once

#include <core/JoinStatus.h>
#include <Structs/CharacterSummary.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct PlayerRecord;

// A join's character picker (JoinService::Choose; docs/re/systems/save-game.md, "A save's header"). No engine.
namespace CharacterChoice
{
// What an .ess file's header says, as BGSLoadGameBuffer 35674 reads it for the Load list.
struct SaveHeader
{
    std::string Name;
    uint32_t Level{};
    std::string Place;
    uint64_t FileTime{}; // when it was saved (a Windows FILETIME)
};
// From an .ess file's first bytes (the magic and the header block); none when they are not a save's.
[[nodiscard]] std::optional<SaveHeader> ParseHeader(std::string_view aBytes) noexcept;

// One of this game's saves: its name (no extension) and its file's first bytes.
struct OwnSave
{
    std::string Name;
    std::string Bytes;
};

// A player's characters in the host's save are its account key, then <account>/2, /3...
[[nodiscard]] bool IsOf(std::string_view aAccount, std::string_view aKey) noexcept;
// The key a character new to the host's save gets: the account's first free one.
[[nodiscard]] std::string NextKey(const std::string& acAccount, const std::vector<CharacterSummary>& acKept) noexcept;

// The picker's rows: the joining game's own character (apBrought), the host's save's characters, then at the main
// menu the newest save of each of this game's characters and a new one; no new one once the player keeps the most.
[[nodiscard]] std::vector<CharacterOption> Options(const std::vector<CharacterSummary>& acKept, const PlayerRecord* apBrought,
                                                   const std::vector<OwnSave>& acOwnSaves, bool aAtMainMenu) noexcept;
} // namespace CharacterChoice
