#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>
#include <string>
#include <utility>

namespace LockOrderAttribution
{
using Range = std::pair<uintptr_t, uintptr_t>;
// A return address and the start of the function it is in.
struct Frame
{
    uintptr_t address{};
    uintptr_t function{};
};
// A hook of ours and the engine function it stands before.
struct Forward
{
    uintptr_t hook{};
    uintptr_t engine{};
    bool operator==(const Forward&) const = default;
};

// Status can run before delayed installation. Only a complete set of hooks is stable for this DLL's lifetime.
class TrackingHooks
{
  public:
    template <class Check> [[nodiscard]] bool Installed(Check aCheck) noexcept
    {
        if (m_verified.load(std::memory_order_relaxed))
            return true;
        if (!aCheck())
            return false;
        m_verified.store(true, std::memory_order_relaxed);
        return true;
    }

  private:
    std::atomic<bool> m_verified{false};
};

// The frame that makes a stack ours, innermost first; -1 when none. The engine called a hook and the hook's own engine
// function ran inside it: a forwarded call is not ours. The innermost run of our frames is the checker itself.
inline int OurFrame(std::span<const Frame> aFrames, Range aModule, std::span<const Forward> aForwards) noexcept
{
    const auto ours = [&](const Frame& acFrame) {
        return acFrame.address >= aModule.first && acFrame.address < aModule.second;
    };
    for (auto it = aFrames.begin(); it != aFrames.end();)
    {
        const auto run = std::find_if(it, aFrames.end(), ours);
        it = std::find_if_not(run, aFrames.end(), ours);
        if (run != it && run != aFrames.begin() &&
            std::ranges::find(aForwards, Forward{std::prev(it)->function, std::prev(run)->function}) == aForwards.end())
            return static_cast<int>(run - aFrames.begin());
    }
    return -1;
}

// The RUNTIME_FUNCTION an UNWIND_INFO continues, or null when its entry is the function's first.
inline const void* ChainedEntry(const uint8_t* apInfo) noexcept
{
    constexpr uint8_t kChained = 4; // UNW_FLAG_CHAININFO
    const size_t codes = (apInfo[2] + 1u) & ~1u;
    return (apInfo[0] >> 3) & kChained ? apInfo + 4 + 2 * codes : nullptr;
}

// The frame's stretches a lock order is taken in, as bits (lock-order.md, Orders the frame keeps apart).
enum Stretch : uint8_t
{
    kElsewhere = 1,
    kMainLoopTasks = 2, // HookMainLoop's drain of MainLoopTasks, main thread
    kOurUpdate = 4,     // HookVMUpdate's World::Update, in the VM update job
    kHavokStep = 8,     // bhkWorld::Step (77851), inside Main::Update / Job_Cell_animations
};

// The stretches named, for a report: "our update+elsewhere".
inline std::string StretchNames(uint8_t aStretches)
{
    std::string names;
    for (const auto& [cBit, cpName] :
         {std::pair{kElsewhere, "elsewhere"}, std::pair{kMainLoopTasks, "main loop tasks"}, std::pair{kOurUpdate, "our update"},
          std::pair{kHavokStep, "havok step"}})
        if (aStretches & cBit)
            names += (names.empty() ? "" : "+") + std::string(cpName);
    return names.empty() ? "none" : names;
}

// An inversion whose reverse order was only ever seen in a stretch that never runs alongside this one. Elsewhere on
// either side, or the reverse also seen elsewhere, is a risk.
inline bool KeptApartByFrame(uint8_t aStretch, uint8_t aReverseStretches) noexcept
{
    // Our update is one job a frame, finished before the next starts (lock-order.md): two of its orders never overlap,
    // whichever worker thread each ran on. The Havok step (bhkWorld::Step 77851) runs inside Main::Update (main thread
    // or Job_Cell_animations joined by WaitFrameJobs before Main::Update returns), never beside main loop tasks.
    // StretchOverlap checks every claim each run.
    return (aStretch == kMainLoopTasks && aReverseStretches == kOurUpdate) ||
           (aStretch == kOurUpdate && aReverseStretches == kMainLoopTasks) || (aStretch == kOurUpdate && aReverseStretches == kOurUpdate) ||
           (aStretch == kMainLoopTasks && aReverseStretches == kHavokStep) || (aStretch == kHavokStep && aReverseStretches == kMainLoopTasks);
}

// Adds a stretch to an edge's history; OR only, so a sighting made while the edge is being published stays.
inline void NoteStretch(std::atomic<uint8_t>& aStretches, uint8_t aStretch) noexcept
{
    if ((aStretches.load(std::memory_order_relaxed) & aStretch) == 0)
        aStretches.fetch_or(aStretch, std::memory_order_relaxed);
}

// An edge's first report of each kind: a risk is reported even after a kept-apart report of the same edge.
inline bool FirstReportOfKind(std::atomic<uint8_t>& aReported, bool aKeptApart) noexcept
{
    const uint8_t cBit = aKeptApart ? 2 : 1;
    return (aReported.fetch_or(cBit) & cBit) == 0;
}

// The frame's claims, checked each run: main loop tasks never run on two threads, never run beside our update or
// another thread's Havok step, and our update never runs on two threads. Once seen, nothing is kept apart for the rest
// of the run.
struct StretchOverlap
{
    std::atomic<uint32_t> Active[3]{};
    std::atomic<bool> Seen{false};

    // True the first time stretches expected apart are seen active together.
    // aMainLoopDepth is this thread's own active kMainLoopTasks count (CenterOnCell inside main loop tasks calls
    // bhkWorld::Step synchronously on the main thread; another thread's count is 0 and trips the overlap check).
    bool Enter(uint8_t aStretch, uint32_t aMainLoopDepth = 0) noexcept
    {
        const int cIndex = Index(aStretch);
        if (cIndex < 0)
            return false;
        const uint32_t cInside = Active[cIndex].fetch_add(1);
        const bool cConflict = (aStretch == kMainLoopTasks && (cInside > 0 || Active[1].load() > 0 || Active[2].load() > 0)) ||
                               (aStretch == kOurUpdate && (Active[0].load() > 0 || cInside > 0)) ||
                               (aStretch == kHavokStep && Active[0].load() > aMainLoopDepth);
        if (!cConflict)
            return false;
        return !Seen.exchange(true);
    }

    void Leave(uint8_t aStretch) noexcept
    {
        if (const int cIndex = Index(aStretch); cIndex >= 0)
            Active[cIndex].fetch_sub(1);
    }

    [[nodiscard]] bool KeptApart(uint8_t aStretch, uint8_t aReverseStretches) const noexcept
    {
        return !Seen.load() && KeptApartByFrame(aStretch, aReverseStretches);
    }

  private:
    static int Index(uint8_t aStretch) noexcept
    {
        return aStretch == kMainLoopTasks ? 0 : aStretch == kOurUpdate ? 1 : aStretch == kHavokStep ? 2 : -1;
    }
};
}
