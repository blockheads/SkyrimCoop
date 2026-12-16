#pragma once

#include <cstddef>
#include <cstdint>

struct _CONTEXT;
namespace HookDiagnostics
{
struct Heap;
}

/**
 * @brief Who allocated and who freed the engine's memory, for crashes on freed memory (an object
 * still listed somewhere after it was deleted). The AddressSanitizer report for the engine's heap.
 *
 * Off unless SKYRIMCOOP_HEAP_HISTORY is set (to the events kept, in millions; default 2): it
 * records every MemoryManager allocation and free with its call stack, which costs frames. On a
 * crash, every register and stack value pointing into a recorded block gets the block's story:
 * allocated where, freed where (thread, ms before the crash), and what took its memory since.
 *
 * The ring only reaches back seconds. SKYRIMCOOP_HEAP_WATCH=0x215A0DB0,... keeps every allocation
 * and free of the blocks holding those addresses since boot, for an object allocated long before
 * the crash: heap addresses repeat from run to run when the game boots the same way, so a crash's
 * addresses can be watched in the next run (`coop_test.py repro --follow` does both runs).
 *
 * SKYRIMCOOP_HEAP_QUARANTINE=<MB> fills freed blocks with 0xDB and holds them back from reuse, so a
 * use after free faults at its first read (on 0xDBDB...) instead of later on whatever reused the
 * memory, with the freed block still in a register for the history to explain.
 *
 * Poison cannot catch a stale pointer that is only read and compared. SKYRIMCOOP_HEAP_GUARD=0x130
 * (block sizes, from a history report) gives blocks of those sizes pages of their own, made
 * inaccessible on free and never reused: the first access after the free faults, at the reader.
 * `coop_test.py repro --heap-history` turns the ring on; scripts/re/crash_report.py names the frames.
 *
 * With the ring or the quarantine on, a block freed twice with no allocation between is logged with both frees
 * (DOUBLE FREE), counted (the harness's `heap`) and not passed on to the engine.
 */
namespace HeapHistory
{
// Empty when no diagnostic was requested. Normal play installs no allocator hooks.
[[nodiscard]] HookDiagnostics::Heap Connect() noexcept;
uint64_t DoubleFrees() noexcept;
// Whether double frees are being counted.
bool Recording() noexcept;
// Into the log: the story of every block the crash's registers and stack point into, and whether
// the faulting access (aFaultAddress) hit a freed guarded block.
void Dump(const _CONTEXT& acContext, uintptr_t aFaultAddress) noexcept;
// Into the log: the story of the block holding one address (a hang's waited lock). Nothing when off.
void Explain(const char* acpWhere, uintptr_t aAddress) noexcept;
} // namespace HeapHistory
