#pragma once

#include <BSCore/BSTHashMap.h>
#include <Primitives.h>

struct QueuedReference;

// QueueReference (13057) and RemoveHandle (13067) index jobs by reference handle.
struct TESQueuedHandles
{
    [[nodiscard]] static TESQueuedHandles* Get() noexcept; // 400332
    uint64_t pad00;
    creation::BSTHashMap<uint32_t, QueuedReference*> jobs;
    uint8_t pad38[0x60];
    BSReadWriteLock lock;
};
static_assert(offsetof(TESQueuedHandles, jobs) == 0x08);
static_assert(offsetof(TESQueuedHandles, lock) == 0x98);
static_assert(sizeof(decltype(TESQueuedHandles::jobs)::Entry) == 0x18);
