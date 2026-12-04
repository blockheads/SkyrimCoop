#pragma once

#include <cstdint>

// A sound's emitter never takes a position that is not finite: one NaN (a followed bone's world) reaches the master
// and reverb volumes through X3DAudioCalculate (68005) and silences the whole mix for good (docs/re/systems/audio.md).
namespace EmitterGuard
{
struct Refusal
{
    uint32_t Count = 0; // positions refused since the game started
    uint32_t SoundId = 0; // the last one's sound
    uint32_t ResourceFile = 0;
};
[[nodiscard]] Refusal Last() noexcept;
} // namespace EmitterGuard
