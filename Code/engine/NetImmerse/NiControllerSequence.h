#pragma once

#include <cstddef>
#include <cstdint>

// A NiControllerManager's named animation (a door's Open/Close): CommonLibSSE-NG NiControllerSequence, read in IDA.
struct NiControllerSequence
{
    enum : uint32_t
    {
        kInactive = 0 // state
    };

    // NiControllerSequence::Activate (72463); fails unless inactive.
    bool Activate(uint8_t aPriority, bool aStartOver, float aWeight, float aEaseIn) noexcept;
    // Its Deactivate (vfunc 0x25: BSAnimGroupSequence overrides it).
    bool Deactivate() noexcept;

    void** vtable;           // 00
    uint8_t pad08[0x40 - 0x08];
    uint32_t cycleType;      // 40, NiTimeController::CycleType: kLoop 0 wraps, the others clamp (72474)
    float frequency;         // 44
    float beginKeyTime;      // 48
    float endKeyTime;        // 4C
    uint8_t pad50[0x68 - 0x50];
    uint32_t state;          // 68
    float offset;            // 6C, -FLT_MAX: the next update starts it (Update 72460)
};
static_assert(offsetof(NiControllerSequence, cycleType) == 0x40);
static_assert(offsetof(NiControllerSequence, frequency) == 0x44);
static_assert(offsetof(NiControllerSequence, beginKeyTime) == 0x48);
static_assert(offsetof(NiControllerSequence, endKeyTime) == 0x4C);
static_assert(offsetof(NiControllerSequence, state) == 0x68);
static_assert(offsetof(NiControllerSequence, offset) == 0x6C);
