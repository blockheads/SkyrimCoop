#pragma once

#include <cstddef>
#include <cstdint>

// One TESQueuedHandles job (13057). Read before Finish or End, which may destroy the job.
struct QueuedReference
{
    uint8_t pad0[0x2C0];
    uint32_t refHandle;
};
static_assert(offsetof(QueuedReference, refHandle) == 0x2C0);
