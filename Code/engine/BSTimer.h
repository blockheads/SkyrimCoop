#pragma once

#include <cstddef>
#include <cstdint>

// The game's clock (CommonLibSSE-NG BSTimer, singleton 410196). Its speed is set through
// SetGlobalTimeMultiplier (68245).
struct BSTimer
{
    static BSTimer* Get() noexcept;
    // The rate the engine last asked for (QGlobalTimeMultiplierTarget). The current one ramps toward it (68246).
    [[nodiscard]] static float RequestedRate() noexcept;

    uint8_t unk0[0x18];
    float Delta;         // 18: the last frame in game time (RealTimeDelta times the multiplier)
    float RealTimeDelta; // 1C: the last frame, seconds, measured at the frame's start (68244)
    uint8_t unk20[0x20];
};
static_assert(offsetof(BSTimer, RealTimeDelta) == 0x1C && sizeof(BSTimer) == 0x40);
