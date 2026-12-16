#pragma once
#include <cstddef>
#include <cstdint>

// The six icon frames loaded for the HUD (406118).
struct CompassFrames
{
    uint32_t quest, door, player, enemy, location, undiscovered;
};
static_assert(offsetof(CompassFrames, player) == 8);
static_assert(sizeof(CompassFrames) == 24);
