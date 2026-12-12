#pragma once
#include <cstddef>
#include <cstdint>

// Steam 1.7.104. Actor::GetMovementController (37792) returns the address of Actor + 0x150.
struct IMovementDrivenControl
{
    uint8_t pad00[0x1C5];
    bool playerControl; // MovementControllerNPC, written by 41709/41710
};
static_assert(offsetof(IMovementDrivenControl, playerControl) == 0x1C5);
