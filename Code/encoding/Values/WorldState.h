#pragma once

#include <Values/GameId.h>
#include <Wire/Archive.h>

#include <cstdint>

// A reference whose change record holds these flags (TESObjectREFR::ChangeFlags) in the sender's game.
struct ChangedReference
{
    GameId Id;
    uint32_t Flags{};

    bool operator==(const ChangedReference&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Flags); }
};

// World state from the host's game (docs/design/world-state-sync.md, step 4).
struct GlobalValue
{
    GameId Id;
    float Value{};

    bool operator==(const GlobalValue&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Value); }
};
