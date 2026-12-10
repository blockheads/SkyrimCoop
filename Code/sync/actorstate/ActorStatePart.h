#pragma once

#include <Wire/Archive.h>

#include <cstdint>

// An actor's state beside its graph, as its owner last had it (one-simulator.md, piece 2): its masked flags,
// drawn hands, noise and alpha. Applied on a copy when its stream reaches Tick.
struct ActorStatePart
{
    bool operator==(const ActorStatePart&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Tick, Flags1, Flags2, HandsUp, Noise, Alpha); }
    uint64_t Tick{};   // the owner's frame, on the session's clock
    uint32_t Flags1{}; // ActorState flags1 under ActorStateRules::kRecordBits1
    uint32_t Flags2{}; // flags2 under kPartBits2
    bool HandsUp{};    // its weapon drawn, settled (weapon state 3), or sheathed (0)
    uint32_t Noise{};  // the noise its actions make now (actionValue, 37711), what detection hears
    float Alpha = 1.0f; // MiddleProcess::alphaMult (+0x2C8): > 1.5f encodes target + 2.0f instant snap
};
