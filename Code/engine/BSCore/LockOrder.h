#pragma once

#include <NoCopyMove.h>
#include <ScopedSet.h>

#include <cstdint>
#include <string>
#include <vector>

// Lock-order checker for the engine's BSReadWriteLock (lockdep): every thread's held locks are
// tracked through hooks on the four lock functions. A deadlock is reported the first time its
// precondition is seen, whether or not this run's timing makes it hang:
// - inversion: one thread took A then B, another takes B while holding A, in conflicting modes
// - self-deadlock: a thread that holds a read lock asks for the write lock (waits forever)
// Disable with the environment variable SKYRIMCOOP_LOCKORDER=0.
namespace LockOrder
{
// A successful nonblocking write: track it for later waits and its normal unlock, without a waiting edge.
void AcquiredWithoutWaiting(const void* apLock, const void* apCaller) noexcept;

// A hook of ours that only passes a frame's engine work through (the main loop's): its frame on a stack does not make
// a report ours. Its code is measured from its unwind entry; one without is a critical log and Stats::Unmeasured.
void IgnoreFrames(const void* apFunction) noexcept;

// This thread's locks are taken in one stretch of the frame (LockOrderAttribution::Stretch) until it ends: an inversion
// against a stretch that never runs alongside is reported as kept apart (lock-order.md).
struct FrameStretch
{
    explicit FrameStretch(uint8_t aStretch) noexcept;
    ~FrameStretch() noexcept;
    NO_COPY_MOVE(FrameStretch);

  private:
    ScopedSet<uint8_t> m_stretch; // put back after the destructor's body
};

inline constexpr uint32_t kMaxReports = 64;

struct Stats
{
    bool Enabled; // tracking hooks installed and stack capture connected
    uint32_t Edges;
    uint32_t Reports; // distinct patterns, including pending and past the text limit
    uint32_t TooDeep;   // acquisitions nested deeper than tracked (no order checks for them)
    uint32_t TableFull;   // lock pairs not recorded because the edge table is full
    uint32_t TableResets; // times the edge table filled up and started over
    bool StretchesOverlapped; // frame stretches expected apart ran at once: nothing is kept apart
    uint32_t Unmeasured;      // IgnoreFrames calls not listed: their frames read as ours
    uint32_t PassThrough;     // pass-through hook ranges measured and listed (of kMaxPassThrough)
    bool DisabledByRequest;   // SKYRIMCOOP_LOCKORDER=0
    uint64_t TrackedDepth;    // Sum of sampled thread depths, including pending acquisitions.
};
// Early status reads return disabled until all delayed tracking hooks have been installed.
[[nodiscard]] Stats GetStats() noexcept;
// Each inversion pattern seen: its asks, how many found the lock held by another thread, how many from the reverse
// order (live). One line each.
std::vector<std::string> GetOverlaps() noexcept;
// The first reports, one line each.
std::vector<std::string> GetReports() noexcept;
} // namespace LockOrder
