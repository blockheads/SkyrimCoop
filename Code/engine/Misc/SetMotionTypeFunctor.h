#pragma once
#include <cstddef>
#include <cstdint>

// SkyrimScript::SetMotionTypeFunctor, constructed by 56232 and run after render by 56332.
struct SetMotionTypeFunctor
{
    void* vtable;
    uint32_t refCount;
    uint32_t stackId;
    uint32_t reference;
    uint32_t motionType;
    void* vm;
    bool allowActivate;
};
static_assert(offsetof(SetMotionTypeFunctor, reference) == 0x10);
static_assert(offsetof(SetMotionTypeFunctor, motionType) == 0x14);
static_assert(offsetof(SetMotionTypeFunctor, allowActivate) == 0x20);
