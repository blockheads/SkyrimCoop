#pragma once

#include <Wire/Archive.h>

#include <cstdint>
#include <string>
#include <vector>

// A character the host's save keeps for a player, as its join's character picker lists it (JoinService).
struct CharacterSummary
{
    // More than a player keeps is a corrupt message.
    static constexpr uint64_t kMaxCharacters = 32;

    uint64_t Id{}; // PlayerRecord::CharacterId
    std::string Name{};
    uint16_t Level{};

    bool operator==(const CharacterSummary&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Name, Level); }
};
