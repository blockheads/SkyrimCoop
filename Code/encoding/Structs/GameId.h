#pragma once

#include <Wire/Archive.h>

#include <compare>
#include <cstdint>
#include <functional>

// A form from the game's data, the same in every game of the session: its plugin's index in the session (ModId) and
// its id within that plugin (BaseId). Empty: none.
struct GameId
{
    GameId() = default;
    GameId(uint32_t aModId, uint32_t aBaseId) noexcept
        : BaseId(aBaseId)
        , ModId(aModId)
    {
    }

    bool operator==(const GameId&) const noexcept = default;
    auto operator<=>(const GameId&) const noexcept = default;
    explicit operator bool() const noexcept { return BaseId || ModId; }
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(BaseId, ModId); }
    [[nodiscard]] uint64_t LogFormat() const noexcept { return static_cast<uint64_t>(ModId) << 32 | BaseId; }

    uint32_t BaseId{};
    uint32_t ModId{};
};

template <> struct std::hash<GameId>
{
    size_t operator()(const GameId& acId) const noexcept { return hash<uint32_t>()(acId.BaseId) ^ (hash<uint32_t>()(acId.ModId) << 1); }
};
