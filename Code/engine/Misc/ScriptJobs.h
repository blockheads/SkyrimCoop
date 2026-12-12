#pragma once
#include <cstddef>
#include <cstdint>

namespace GuestScripts
{
struct DelayFunctor
{
    void* pVtable;
    uint32_t refCount;
    uint32_t stackId;
};
static_assert(offsetof(DelayFunctor, stackId) == 0xc && sizeof(DelayFunctor) == 0x10);
} // namespace GuestScripts

// Filled by 56218, consumed by 56098. CommonLibSSE-NG RemoveItemFunctor.
struct RemoveItemFunctor
{
    GuestScripts::DelayFunctor job;
    uint32_t source, destination, item, count;
    bool silent;
    uint8_t pad21[7];
    void* vm;
};
static_assert(offsetof(RemoveItemFunctor, item) == 0x18 && offsetof(RemoveItemFunctor, count) == 0x1c);
static_assert(offsetof(RemoveItemFunctor, vm) == 0x28 && sizeof(RemoveItemFunctor) == 0x30);
