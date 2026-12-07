#pragma once

#include <Wire/Archive.h>

#include <cstdint>

// The Skyrim runtime and SKSE a game runs, packed as SKSE packs them (major << 24 | minor << 16 |
// build << 4 | sub): the same in every game of a session (docs/design/join-flow.md, stage 2; sync/core/Versions.h).
struct GameVersions
{
    uint32_t Runtime{};
    uint32_t Skse{};

    bool operator==(const GameVersions&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Runtime, Skse); }
};
