#include <HookSwitch.h>

#include "BSCore/LockOrder.h"
#include "BSCore/LockOrderHistory.h"
#include "BSCore/LockOrderAttribution.h"

#include <Hooks/Diagnostics.h>
#include <ExtraData/ExtraDataList.h>
#include <Hooks/Handoff.h>
#include <Hooks/SkseBranchPatch.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <intrin.h>
#include <mutex>
#include <span>
#include <type_traits>
#include <utility>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <VersionDb.h>
#include <RuntimeVersion.h>
#include <ScopedSet.h>
#include <Functions/Core.h>

extern "C" IMAGE_DOS_HEADER __ImageBase; // NOLINT(readability-redundant-declaration): mem declares it in its namespace

// BSReadWriteLock (1.6.1170): {uint32 writer thread id, uint32 lock word}. The word holds the
// reader count, or 0x80000001 plus nested acquisitions while a thread writes. The writer may
// lock again in either mode. A write waits for the word to reach 0 and readers never wait for
// a waiting writer, so read-read never deadlocks; a reader asking to write deadlocks itself.

namespace
{
constexpr uint8_t cRead = 0;
constexpr uint8_t cWrite = 1;

bool Conflicts(uint8_t aFirst, uint8_t aSecond)
{
    return aFirst == cWrite || aSecond == cWrite;
}

const char* ModeName(uint8_t aMode)
{
    return aMode == cWrite ? "write" : "read";
}

struct Held
{
    const void* Lock;
    uint64_t Caller;
    uint8_t Mode;
    bool Acquired;

    bool operator==(const Held&) const noexcept = default;
};
static_assert(std::is_trivially_copyable_v<Held>); // the hang diagnostic takes a byte copy

// Each thread writes its own entries. CountOverlap checks the other threads for a live reverse order.
struct ThreadSlot
{
    std::atomic<uint32_t> ThreadId;
    std::atomic<uint32_t> Depth; // can exceed the stored entries
    std::atomic<bool> InHistory;
    Held Entries[24]{};
};

ThreadSlot s_threads[512];
std::atomic<uint32_t> s_threadCount{0};
thread_local ThreadSlot* t_slot = nullptr;
thread_local bool t_reporting = false;
thread_local uint8_t t_stretch = LockOrderAttribution::kElsewhere;
thread_local uint32_t t_mainLoopDepth = 0;
LockOrderAttribution::StretchOverlap s_stretchOverlap;

// Observed "Outer held, then Inner taken" pairs, keyed by the locks and both modes.
constexpr uint8_t cManyThreads = 4;
struct Edge
{
    std::atomic<uint64_t> Key;
    std::atomic<uint16_t> Stack; // nonzero publishes the first observation, even when capture failed
    std::atomic<uint8_t> Flags; // risk, kept apart by the frame, seen on many threads
    std::atomic<uint8_t> Stretches; // every stretch of the frame it was seen in (LockOrderAttribution::Stretch)
    uint32_t ThreadId;
    uint64_t OuterCaller;
    uint64_t InnerCaller;
};

static_assert(sizeof(Edge) == 32); // a hot reload hands the table over
constexpr size_t cEdgeCapacity = 1 << 20;
// 32MB, allocated once per game: a hot reload hands it to the next plugin (the old plugin's
// image is never freed, so a static table would stay behind with it on every reload).
Edge* s_edges = nullptr;
constexpr char cEdgesHandoffKey[] = "lock_order_edges";
std::atomic<uint32_t> s_edgeCount{0};
std::atomic<uint32_t> s_tooDeep{0};
std::atomic<uint32_t> s_tableFull{0};
std::atomic<uint32_t> s_tableResets{0};
std::atomic<bool> s_clearing{false};
std::atomic<bool> s_resetRequested{false};

// Different objects can reach the same lock calls from different paths. Share only identical stacks.
constexpr size_t cPairFrames = 24;
constexpr uint16_t cNoStack = UINT16_MAX;
struct PairStack
{
    std::atomic<bool> Claimed;
    std::atomic<bool> Ready;
    std::array<uintptr_t, cPairFrames> Frames{};
    size_t Count{};
};
PairStack s_pairStacks[8192];

// Called once for the first new edge of an acquisition. Never wait on a concurrent publisher.
uint16_t RememberStack()
{
    const auto cCapture = HookDiagnostics::Get().CaptureStack;
    if (!cCapture)
        return cNoStack;
    const ScopedSet cScope(t_reporting, true);
    void* frames[cPairFrames];
    const int count = cCapture(frames, static_cast<int>(cPairFrames), 1);
    if (count <= 0 || count > static_cast<int>(cPairFrames))
        return cNoStack;
    const auto cCount = static_cast<size_t>(count);
    std::array<uintptr_t, cPairFrames> addresses{};
    uint64_t hash = 0;
    for (size_t i = 0; i < cCount; ++i)
    {
        addresses[i] = reinterpret_cast<uintptr_t>(frames[i]);
        hash = (hash ^ addresses[i]) * 0x9E3779B97F4A7C15ull;
    }
    hash ^= hash >> 32;
    for (size_t probe = 0; probe < 32; ++probe)
    {
        const auto index = (hash + probe) % std::size(s_pairStacks);
        auto& slot = s_pairStacks[index];
        if (slot.Ready.load(std::memory_order_acquire))
        {
            if (slot.Count != cCount || slot.Frames != addresses)
                continue;
        }
        else
        {
            if (slot.Claimed.exchange(true, std::memory_order_relaxed))
                continue;
            slot.Frames = addresses;
            slot.Count = cCount;
            slot.Ready.store(true, std::memory_order_release);
        }
        return static_cast<uint16_t>(index + 1);
    }
    return cNoStack;
}

// Each inversion pattern's asks: how many found the asked lock held by another thread, and how many by one inside the
// reverse order (LockOrderHistory::OverlapOf). A pattern never live is history only.
struct OverlapCount
{
    std::atomic<uint64_t> Pattern;
    std::atomic<bool> Ready;
    uint64_t Callers[4]{}; // ours outer > inner, theirs outer > inner
    std::atomic<uint32_t> Asks, Contended, Live;
};
OverlapCount s_overlaps[256];

OverlapCount* OverlapOfPattern(uint64_t aPattern, const uint64_t (&acCallers)[4])
{
    aPattern |= 1;
    for (size_t probe = 0; probe < 32; ++probe)
    {
        auto& slot = s_overlaps[(aPattern + probe) & (std::size(s_overlaps) - 1)];
        uint64_t seen = slot.Pattern.load(std::memory_order_acquire);
        if (seen == 0 && slot.Pattern.compare_exchange_strong(seen, aPattern))
        {
            std::copy(std::begin(acCallers), std::end(acCallers), slot.Callers);
            slot.Ready.store(true, std::memory_order_release);
            return &slot;
        }
        if (seen == aPattern)
            return &slot;
    }
    return nullptr;
}

// Report each pattern (the call sites involved) once, not once per pair of objects.
std::atomic<uint64_t> s_reportedPatterns[1024];
std::atomic<uint32_t> s_reportCount{0};

bool s_enabled = false;
bool s_disabledByRequest = false;
uintptr_t s_engineBase = 0;
uintptr_t s_engineEnd = 0;
uintptr_t s_ourBase = 0;
uintptr_t s_ourEnd = 0;
// Each hook of ours and its engine function, filled as the hooks are installed.
std::mutex s_forwardsLock;
std::vector<LockOrderAttribution::Forward> s_forwards;
thread_local bool t_changedCall = false;

// The start of the function an address is in: its first unwind entry's. A leaf without one is itself.
uintptr_t FunctionStart(uintptr_t aAddress)
{
    DWORD64 base = 0;
    const auto* entry = RtlLookupFunctionEntry(aAddress, &base, nullptr);
    if (!entry)
        return aAddress;
    while (const auto* chained = LockOrderAttribution::ChainedEntry(reinterpret_cast<const uint8_t*>(base + entry->UnwindData)))
        entry = static_cast<const RUNTIME_FUNCTION*>(chained);
    return static_cast<uintptr_t>(base + entry->BeginAddress);
}

bool InOurDll(uint64_t aAddress)
{
    return aAddress >= s_ourBase && aAddress < s_ourEnd;
}

// The frame of a stack that makes it ours, or -1.
template <class Address> int OurFrame(std::span<const Address> aStack)
{
    std::array<LockOrderAttribution::Frame, 32> frames{};
    const auto count = std::min(aStack.size(), frames.size());
    // A return address can lie just past its function when the call is the last instruction.
    for (size_t i = 0; i < count; ++i)
        frames[i] = {static_cast<uintptr_t>(aStack[i]), FunctionStart(static_cast<uintptr_t>(aStack[i]) - 1)};
    const std::scoped_lock _(s_forwardsLock);
    return LockOrderAttribution::OurFrame(std::span(frames).first(count), {s_ourBase, s_ourEnd}, s_forwards);
}

std::mutex s_reportLock;
std::vector<std::string> s_reports;

// Destroyed extra data lists' locks (ExtraDataList__Destroy 11572): a list at a reused address starts with no pairs.
LockOrderHistory::LockGenerations<1 << 16> s_generations;

uint32_t GenerationOf(const void* apLock)
{
    return s_generations.Of(reinterpret_cast<uint64_t>(apLock));
}

uint64_t PairOf(const void* apOuter, const void* apInner, uint8_t aOuterMode, uint8_t aInnerMode)
{
    return LockOrderHistory::Key(reinterpret_cast<uint64_t>(apOuter), reinterpret_cast<uint64_t>(apInner), aOuterMode, aInnerMode,
                                 GenerationOf(apOuter), GenerationOf(apInner));
}

struct ListDestroyed : Hooks::Detour<11572>
{
    static void* Hook(void* apList)
    {
        void* pResult = Real(apList);
        s_generations.Destroyed(reinterpret_cast<uint64_t>(&static_cast<ExtraDataList*>(apList)->lock));
        return pResult;
    }
};

uint64_t EdgeKey(const void* apOuter, const void* apInner)
{
    uint64_t hash = reinterpret_cast<uint64_t>(apOuter) * 0x9E3779B97F4A7C15ull;
    hash ^= _rotl64(reinterpret_cast<uint64_t>(apInner), 31) * 0xC2B2AE3D27D4EB4Full;
    hash ^= hash >> 29;
    return hash | 1;
}

Edge* FindEdge(const void* apOuter, const void* apInner, uint8_t aOuterMode, uint8_t aInnerMode)
{
    const uint64_t cKey = PairOf(apOuter, apInner, aOuterMode, aInnerMode);
    for (size_t probe = 0; probe < 64; ++probe)
    {
        Edge& edge = s_edges[(cKey + probe) & (cEdgeCapacity - 1)];
        const uint64_t cSeen = edge.Key.load(std::memory_order_acquire);
        if (cSeen == cKey)
            return edge.Stack.load(std::memory_order_acquire) ? &edge : nullptr;
        if (cSeen == 0)
            return nullptr;
    }
    return nullptr;
}

// Never recycle a first observation under a reader or publisher. Retry on a later acquisition.
void ResetEdges()
{
    bool expected = false;
    if (!s_clearing.compare_exchange_strong(expected, true))
        return;
    for (const auto& slot : s_threads)
        if (slot.InHistory.load())
        {
            s_clearing.store(false);
            return;
        }
    for (Edge& edge : std::span(s_edges, cEdgeCapacity))
    {
        edge.Key.store(0, std::memory_order_relaxed);
        edge.Stack.store(0, std::memory_order_relaxed);
        edge.Flags.store(0, std::memory_order_relaxed);
        edge.Stretches.store(0, std::memory_order_relaxed);
    }
    s_edgeCount.store(0, std::memory_order_relaxed);
    s_resetRequested.store(false, std::memory_order_relaxed);
    s_tableResets.fetch_add(1, std::memory_order_relaxed);
    s_clearing.store(false);
}

bool FirstOfPattern(uint64_t aPattern)
{
    aPattern |= 1;
    for (size_t probe = 0; probe < 32; ++probe)
    {
        auto& slot = s_reportedPatterns[(aPattern + probe) & (std::size(s_reportedPatterns) - 1)];
        uint64_t seen = slot.load(std::memory_order_acquire);
        if (seen == aPattern)
            return false;
        if (seen == 0 && slot.compare_exchange_strong(seen, aPattern))
            return true;
        if (seen == aPattern)
            return false;
    }
    return false;
}

void RecordEdge(const Held& acOuter, const void* apInner, uint8_t aInnerMode, uint64_t aInnerCaller, uint32_t aThreadId,
                uint16_t& aStack)
{
    const uint64_t cKey = PairOf(acOuter.Lock, apInner, acOuter.Mode, aInnerMode);
    for (size_t probe = 0; probe < 64; ++probe)
    {
        Edge& edge = s_edges[(cKey + probe) & (cEdgeCapacity - 1)];
        uint64_t seen = edge.Key.load(std::memory_order_acquire);
        if (seen == 0 && edge.Key.compare_exchange_strong(seen, cKey, std::memory_order_acq_rel))
        {
            if (!aStack)
                aStack = RememberStack();
            edge.ThreadId = aThreadId;
            edge.OuterCaller = acOuter.Caller;
            edge.InnerCaller = aInnerCaller;
            LockOrderAttribution::NoteStretch(edge.Stretches, t_stretch);
            edge.Stack.store(aStack, std::memory_order_release);
            if (s_edgeCount.fetch_add(1, std::memory_order_relaxed) >= cEdgeCapacity / 2)
                s_resetRequested.store(true, std::memory_order_relaxed);
            return;
        }

        if (seen == cKey)
        {
            if ((!edge.Stack.load(std::memory_order_acquire) || edge.ThreadId != aThreadId) &&
                !(edge.Flags.load(std::memory_order_relaxed) & cManyThreads))
                edge.Flags.fetch_or(cManyThreads, std::memory_order_relaxed);
            LockOrderAttribution::NoteStretch(edge.Stretches, t_stretch);
            return;
        }
    }
    s_tableFull.fetch_add(1, std::memory_order_relaxed);
    s_resetRequested.store(true, std::memory_order_relaxed);
}

// "SkyrimSE.exe+0x1234" without the loader lock (the reporting thread may hold engine locks).
std::pair<const char*, uint64_t> AddressParts(uint64_t aAddress) noexcept
{
    if (aAddress >= s_engineBase && aAddress < s_engineEnd)
        return {"SkyrimSE.exe+", aAddress - s_engineBase};
    if (aAddress >= s_ourBase && aAddress < s_ourEnd)
        return {"SkyrimCoop.dll+", aAddress - s_ourBase};
    return {"", aAddress};
}

std::string FormatAddress(uint64_t aAddress)
{
    const auto [module, offset] = AddressParts(aAddress);
    return std::format("{}{:#x}", module, offset);
}

// Return sites in lock_order_known-1.7.104.txt. Never dereference a possible owner to identify it.
const char* LockType(uint64_t aCaller)
{
    if constexpr (SkyrimRuntime::Name == "1.7.104.0")
        switch (aCaller - s_engineBase)
        {
        case 0x187A10:
        case 0x18772F:
            return "ExtraAliasInstanceArray";
        case 0x17294B:
        case 0x167487:
            return "ExtraDataList";
        case 0x3D85C7:
        case 0x3D863F:
        case 0x3D9288:
            return "TESQuest";
        default:
            break;
        }
    return "BSReadWriteLock";
}

// CrashHandler has resumed the sampled threads. Copy only our fixed slots, never the locks they name.
// Do not wait for a writer, the report mutex or the loader. A moving stack can miss this sample.
void LogHeldLocks()
{
    const ScopedSet guard(t_reporting, true);
    const auto count = std::min<size_t>(s_threadCount.load(), std::size(s_threads));
    for (const ThreadSlot& slot : std::span(s_threads, count))
    {
        const auto depth = slot.Depth.load(std::memory_order_acquire);
        if (!depth)
            continue;
        const auto thread = slot.ThreadId.load(std::memory_order_acquire);
        const auto stored = std::min<size_t>(depth, std::size(slot.Entries));
        const auto copy = [&](Held* apTo) {
            const auto size = stored * sizeof(Held);
            SIZE_T copied = 0;
            return ReadProcessMemory(GetCurrentProcess(), slot.Entries, apTo, size, &copied) && copied == size;
        };
        decltype(ThreadSlot::Entries) first{}, second{};
        if (!copy(first) || !copy(second) || slot.Depth.load(std::memory_order_acquire) != depth ||
            !std::equal(first, first + stored, second))
        {
            spdlog::error("LockOrder: thread {} lock entries changed or unreadable", thread);
            continue;
        }
        spdlog::error("LockOrder: thread {} ({} of {} tracked entries)", thread, stored, depth);
        for (const Held& entry : std::span(first, stored))
        {
            const auto [module, offset] = AddressParts(entry.Caller);
            spdlog::error("  {} {} {} ({}) from {}{:#x}", entry.Acquired ? "holds" : "WAITS FOR", ModeName(entry.Mode),
                          entry.Lock, LockType(entry.Caller), module, offset);
        }
    }
    spdlog::error("LockOrder: end of held locks ({} edges, {} reports)", s_edgeCount.load(), s_reportCount.load());
}

std::string DescribeLock(const void* apLock, uint64_t aCaller)
{
    return std::format("{} ({})", apLock, LockType(aCaller));
}

// aPattern identifies the call sites involved; each pattern is reported once. Reports our DLL brought about on the
// reporting thread are tagged "[ours]" (lock-order.md).
template <class Message>
void Report(uint64_t aPattern, uint64_t aHeldCaller, uint64_t aCaller, Message aDescribe, const Edge* apReverse = nullptr)
{
    if (!FirstOfPattern(aPattern))
        return;
    const ScopedSet cScope(t_reporting, true);
    const uint32_t cIndex = s_reportCount.fetch_add(1, std::memory_order_relaxed);
    if (cIndex < LockOrder::kMaxReports)
    {
        auto message = aDescribe();
        void* frames[32];
        const auto cCapture = HookDiagnostics::Get().CaptureStack;
        const int cCount = cCapture ? cCapture(frames, 32, 1) : 0;
        std::string stack;
        // Our frames above the engine's lock call are this checker itself.
        std::array<uintptr_t, 32> addresses{};
        const auto cCaptured = static_cast<size_t>(std::clamp(cCount, 0, 32));
        for (size_t i = 0; i < cCaptured; ++i)
        {
            const auto cFrame = reinterpret_cast<uint64_t>(frames[i]);
            addresses[i] = cFrame;
            stack += std::format("\n  backtrace #{:02} {}", i, FormatAddress(cFrame));
        }
        std::string why;
        if (InOurDll(aHeldCaller) || InOurDll(aCaller))
            why = "\n  ours: our DLL takes one of the locks";
        else if (t_changedCall)
            why = "\n  ours: a hook changed this call";
        else if (const int cOurs = OurFrame(std::span<const uintptr_t>(addresses).first(cCaptured)); cOurs >= 0)
            why = std::format("\n  ours from backtrace #{:02} {}", cOurs, FormatAddress(addresses[static_cast<size_t>(cOurs)]));
        if (!why.empty())
        {
            message = "[ours] " + message;
            stack = why + stack;
        }
        if (apReverse)
        {
            stack += std::format("\n  first reverse dependency on thread {}", apReverse->ThreadId);
            const auto id = apReverse->Stack.load(std::memory_order_acquire);
            if (!id || id > std::size(s_pairStacks))
                stack += " (stack unavailable)";
            else
            {
                const auto& other = s_pairStacks[id - 1];
                if (const int ours = OurFrame(std::span<const uintptr_t>(other.Frames).first(other.Count)); ours >= 0)
                    stack += std::format("\n  reverse ours from backtrace #{:02} {}", ours,
                                         FormatAddress(other.Frames[static_cast<size_t>(ours)]));
                for (size_t i = 0; i < other.Count; ++i)
                    stack += std::format("\n  backtrace #{:02} {}", i, FormatAddress(other.Frames[i]));
            }
        }
        spdlog::error("LockOrder: {}{}", message, stack);
        spdlog::default_logger()->flush();

        std::scoped_lock _(s_reportLock);
        s_reports.push_back(std::move(message));
    }
}

ThreadSlot* CurrentSlot(uint32_t aThreadId)
{
    if (t_slot)
        return t_slot;
    const uint32_t cIndex = s_threadCount.fetch_add(1, std::memory_order_acq_rel);
    if (cIndex >= std::size(s_threads))
    {
        s_threadCount.store(static_cast<uint32_t>(std::size(s_threads)), std::memory_order_relaxed);
        return nullptr;
    }
    t_slot = &s_threads[cIndex];
    t_slot->ThreadId.store(aThreadId, std::memory_order_release);
    return t_slot;
}

// An inverted ask: is another thread holding the asked lock now, from the reverse order? Live reports strictly.
void CountOverlap(uint64_t aPattern, const Held& acHeld, const void* apLock, uint8_t aMode, uint64_t aCaller,
                  uint32_t aThreadId, const Edge& acReverse)
{
    const uint64_t cCallers[4]{acHeld.Caller, aCaller, acReverse.OuterCaller, acReverse.InnerCaller};
    OverlapCount* pCount = OverlapOfPattern(aPattern, cCallers);
    if (!pCount)
        return;
    pCount->Asks.fetch_add(1, std::memory_order_relaxed);
    const auto* pWords = static_cast<const volatile uint32_t*>(apLock);
    if (pWords[0] == 0 && pWords[1] == 0)
        return;
    using LockOrderHistory::Overlap;
    Overlap overlap = Overlap::kNone;
    uint32_t holder = 0;
    const uint32_t cThreads = std::min<uint32_t>(s_threadCount.load(std::memory_order_acquire), static_cast<uint32_t>(std::size(s_threads)));
    for (uint32_t t = 0; t < cThreads && overlap != Overlap::kLive; ++t)
    {
        const ThreadSlot& cSlot = s_threads[t];
        const uint32_t cId = cSlot.ThreadId.load(std::memory_order_acquire);
        if (cId == aThreadId)
            continue;
        const uint32_t cStored = std::min<uint32_t>(cSlot.Depth.load(std::memory_order_acquire), static_cast<uint32_t>(std::size(cSlot.Entries)));
        const Overlap cOverlap = LockOrderHistory::OverlapOf(std::span(cSlot.Entries, cStored), apLock, acReverse.OuterCaller);
        if (cOverlap > overlap)
        {
            overlap = cOverlap;
            holder = cId;
        }
    }
    if (overlap == Overlap::kNone)
        return;
    pCount->Contended.fetch_add(1, std::memory_order_relaxed);
    if (overlap != Overlap::kLive)
        return;
    pCount->Live.fetch_add(1, std::memory_order_relaxed);
    Report(aPattern ^ 0x4C495645ull, acHeld.Caller, aCaller, [&] {
        return std::format("live lock order inversion [{} > {} vs {} > {}]: thread {} holds {} for {} (taken by {}) "
                           "and asks for {} for {} while thread {} holds it from the reverse order",
                           FormatAddress(acHeld.Caller), FormatAddress(aCaller), FormatAddress(acReverse.OuterCaller),
                           FormatAddress(acReverse.InnerCaller), aThreadId, DescribeLock(acHeld.Lock, acHeld.Caller),
                           ModeName(acHeld.Mode), FormatAddress(acHeld.Caller), DescribeLock(apLock, aCaller),
                           ModeName(aMode), holder);
    }, &acReverse);
}

// Check before a lock can block. Mark the entry acquired only once the engine returns.
int BeginAcquire(const void* apLock, uint8_t aMode, uint64_t aCaller)
{
    const uint32_t cThreadId = GetCurrentThreadId();
    ThreadSlot* pSlot = CurrentSlot(cThreadId);
    if (!pSlot)
        return -1;

    const uint32_t cDepth = pSlot->Depth.load(std::memory_order_relaxed);
    const uint32_t cStored = std::min<uint32_t>(cDepth, static_cast<uint32_t>(std::size(pSlot->Entries)));
    const bool cRecursive = *static_cast<const volatile uint32_t*>(apLock) == cThreadId;

    if (!cRecursive && cStored)
    {
        if (s_resetRequested.load(std::memory_order_relaxed))
            ResetEdges();
        // Publish before checking the reset flag, paired with the opposite order in ResetEdges.
        pSlot->InHistory.store(true);
        const bool cClearing = s_clearing.load();
        uint16_t stack = 0;
        for (uint32_t i = 0; i < cStored; ++i)
        {
            const Held& cHeld = pSlot->Entries[i];
            if (cHeld.Lock == apLock)
            {
                if (aMode == cWrite && cHeld.Mode == cRead)
                    Report(EdgeKey(reinterpret_cast<const void*>(cHeld.Caller), reinterpret_cast<const void*>(aCaller)), cHeld.Caller, aCaller, [&] {
                        return std::format("self-deadlock [{} > {}]: thread {} asks for the write lock on {} while it "
                                           "holds the read lock",
                                           FormatAddress(cHeld.Caller), FormatAddress(aCaller), cThreadId,
                                           DescribeLock(apLock, cHeld.Caller));
                    });
                continue;
            }

            if (cClearing)
                continue;
            RecordEdge(cHeld, apLock, aMode, aCaller, cThreadId, stack);

            // Another thread took this lock first, then the one we hold: does each block the other?
            // One thread alone cannot deadlock on order (the loader takes extra-data locks in both
            // orders): the reverse order must come from another thread.
            for (uint8_t theirHeld = 0; theirHeld < 2; ++theirHeld)
                for (uint8_t theirWant = 0; theirWant < 2; ++theirWant)
                {
                    if (!Conflicts(theirWant, cHeld.Mode) || !Conflicts(aMode, theirHeld))
                        continue;
                    Edge* pReverse = FindEdge(apLock, cHeld.Lock, theirHeld, theirWant);
                    if (!pReverse || (pReverse->ThreadId == cThreadId && !(pReverse->Flags.load(std::memory_order_relaxed) & cManyThreads)))
                        continue;
                    const uint64_t cPattern =
                        EdgeKey(reinterpret_cast<const void*>(cHeld.Caller), reinterpret_cast<const void*>(aCaller)) ^
                        _rotl64(EdgeKey(reinterpret_cast<const void*>(pReverse->OuterCaller),
                                        reinterpret_cast<const void*>(pReverse->InnerCaller)), 17);
                    CountOverlap(cPattern, cHeld, apLock, aMode, aCaller, cThreadId, *pReverse);
                    // Kept apart is its own report: the same pattern from anywhere else is still reported.
                    const bool cKeptApart = s_stretchOverlap.KeptApart(t_stretch, pReverse->Stretches.load(std::memory_order_relaxed));
                    if (!LockOrderAttribution::FirstReportOfKind(pReverse->Flags, cKeptApart))
                        continue;
                    Report(cKeptApart ? cPattern ^ 0x4B455054ull : cPattern, cHeld.Caller, aCaller, [&] {
                        const auto held = DescribeLock(cHeld.Lock, cHeld.Caller);
                        const auto asked = DescribeLock(apLock, aCaller);
                        return std::format(
                            "{}lock order inversion [{} > {} vs {} > {}]: thread {} holds {} for {} (taken by {}) and asks "
                            "for {} for {} (by {}); thread {} held {} for {} (taken by {}) and asked for {} for {} (by {}); "
                            "this side in {}, the other seen in {}",
                            cKeptApart ? "kept apart by the frame: " : "", FormatAddress(cHeld.Caller), FormatAddress(aCaller),
                            FormatAddress(pReverse->OuterCaller), FormatAddress(pReverse->InnerCaller), cThreadId, held,
                            ModeName(cHeld.Mode), FormatAddress(cHeld.Caller), asked, ModeName(aMode), FormatAddress(aCaller),
                            pReverse->ThreadId, asked, ModeName(theirHeld), FormatAddress(pReverse->OuterCaller), held,
                            ModeName(theirWant), FormatAddress(pReverse->InnerCaller), LockOrderAttribution::StretchNames(t_stretch),
                            LockOrderAttribution::StretchNames(pReverse->Stretches.load(std::memory_order_relaxed)));
                    }, pReverse);
                }
        }
        pSlot->InHistory.store(false, std::memory_order_release);
    }

    // Publish the waiting entry before the engine can block. Keep counting past the storage limit for Release.
    const bool stored = cDepth < std::size(pSlot->Entries);
    if (stored)
        pSlot->Entries[cDepth] = {apLock, aCaller, aMode, false};
    else
        s_tooDeep.fetch_add(1, std::memory_order_relaxed);
    pSlot->Depth.store(cDepth + 1, std::memory_order_release);
    return stored ? static_cast<int>(cDepth) : -1;
}

void EndAcquire(int aEntry)
{
    if (aEntry >= 0 && t_slot)
        t_slot->Entries[aEntry].Acquired = true;
}

void Release(const void* apLock, uint8_t aMode)
{
    ThreadSlot* pSlot = t_slot;
    if (!pSlot)
        return;
    const uint32_t cDepth = pSlot->Depth.load(std::memory_order_relaxed);
    if (cDepth == 0)
        return; // Taken by code that inlines the lock: not tracked.
    const uint32_t cStored = std::min<uint32_t>(cDepth, static_cast<uint32_t>(std::size(pSlot->Entries)));

    // The newest entry for this lock, preferring the same mode.
    int found = -1;
    for (int i = static_cast<int>(cStored) - 1; i >= 0; --i)
        if (pSlot->Entries[i].Lock == apLock)
        {
            if (found < 0)
                found = i;
            if (pSlot->Entries[i].Mode == aMode)
            {
                found = i;
                break;
            }
        }

    if (found < 0)
    {
        if (cDepth > cStored)
            pSlot->Depth.store(cDepth - 1, std::memory_order_release); // An untracked deep entry.
        return;
    }
    for (uint32_t i = static_cast<uint32_t>(found); i + 1 < cStored; ++i)
        pSlot->Entries[i] = pSlot->Entries[i + 1];
    pSlot->Depth.store(cDepth - 1, std::memory_order_release);
}

struct LockForRead : Hooks::Detour<68233>
{
    static constexpr bool kRecorded = false;
    static void Hook(BSReadWriteLock* apLock)
    {
        if (t_reporting)
            return Real(apLock);
        const int cEntry = BeginAcquire(apLock, cRead, reinterpret_cast<uint64_t>(_ReturnAddress()));
        Real(apLock);
        EndAcquire(cEntry);
    }
};

struct LockForWrite : Hooks::Detour<68234>
{
    static constexpr bool kRecorded = false;
    static void Hook(BSReadWriteLock* apLock)
    {
        if (t_reporting)
            return Real(apLock);
        const int cEntry = BeginAcquire(apLock, cWrite, reinterpret_cast<uint64_t>(_ReturnAddress()));
        Real(apLock);
        EndAcquire(cEntry);
    }
};

struct UnlockForRead : Hooks::Detour<68239>
{
    static constexpr bool kRecorded = false;
    static void Hook(BSReadWriteLock* apLock)
    {
        if (!t_reporting)
            Release(apLock, cRead);
        Real(apLock);
    }
};

struct UnlockForWrite : Hooks::Detour<68240>
{
    static constexpr bool kRecorded = false;
    static void Hook(BSReadWriteLock* apLock)
    {
        if (!t_reporting)
            Release(apLock, cWrite);
        Real(apLock);
    }
};

void ModuleRange(HMODULE aModule, uintptr_t& aBase, uintptr_t& aEnd)
{
    aBase = reinterpret_cast<uintptr_t>(aModule);
    const auto* pDos = reinterpret_cast<const IMAGE_DOS_HEADER*>(aModule);
    const auto* pNt = reinterpret_cast<const IMAGE_NT_HEADERS*>(aBase + static_cast<uintptr_t>(pDos->e_lfanew));
    aEnd = aBase + pNt->OptionalHeader.SizeOfImage;
}

Hooks::Initializer s_lockOrderHooks([] {
    const HookGate cGate(__FILE__);
    char value[8]{};
    s_disabledByRequest = GetEnvironmentVariableA("SKYRIMCOOP_LOCKORDER", value, sizeof(value)) > 0 && value[0] == '0';
    if (s_disabledByRequest)
        return;

    if (const auto cHandoff = Hooks::TakeHandoff(cEdgesHandoffKey))
    {
        uintptr_t address = 0;
        std::from_chars(cHandoff->data(), cHandoff->data() + cHandoff->size(), address);
        s_edges = reinterpret_cast<Edge*>(address);
    }
    if (s_edges)
        ResetEdges(); // The previous plugin's pairs name its call sites.
    else
        s_edges = static_cast<Edge*>(VirtualAlloc(nullptr, sizeof(Edge) * cEdgeCapacity, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!s_edges)
        return;
    Hooks::AtUnload([] {
        Hooks::HandOff(cEdgesHandoffKey, std::to_string(reinterpret_cast<uintptr_t>(s_edges)));
    });

    ModuleRange(GetModuleHandleW(nullptr), s_engineBase, s_engineEnd);
    ModuleRange(reinterpret_cast<HMODULE>(&__ImageBase), s_ourBase, s_ourEnd);

    // Reload installs the detours one at a time while Skyrim workers run. An unobserved
    // acquire is safe to release. Missing its release would leave a stale entry on that thread.
    Hooks::Install<UnlockForRead>();
    Hooks::Install<UnlockForWrite>();
    Hooks::Install<LockForRead>();
    Hooks::Install<LockForWrite>();
    Hooks::Install<ListDestroyed>();
    s_enabled = true;
    if (const auto& services = HookDiagnostics::Get(); services.SetHangDiagnostic && !Hooks::PatchesSuppressed())
    {
        services.SetHangDiagnostic(&LogHeldLocks);
        // It keeps the lock in rdi while it sleeps.
        ENGINE_FUNCTION(lockSpinLock, 13663);
        services.SetSpinLockWait(reinterpret_cast<uint64_t>(lockSpinLock.Get()),
                                 [](const CONTEXT& acFrame) -> uint64_t { return acFrame.Rdi; });
    }
    spdlog::info("LockOrder: tracking BSReadWriteLock at SkyrimSE.exe+{:#x}",
                 reinterpret_cast<uintptr_t>(Engine::Function<68233>{}.Get()) - s_engineBase);
});
} // namespace

namespace LockOrder
{
void AcquiredWithoutWaiting(const void* apLock, const void* apCaller) noexcept
{
    if (!s_enabled || t_reporting)
        return;
    ThreadSlot* pSlot = CurrentSlot(GetCurrentThreadId());
    if (!pSlot)
        return;
    const uint32_t cDepth = pSlot->Depth.load(std::memory_order_relaxed);
    if (cDepth < std::size(pSlot->Entries))
        pSlot->Entries[cDepth] = {apLock, reinterpret_cast<uint64_t>(apCaller), cWrite, true};
    else
        s_tooDeep.fetch_add(1, std::memory_order_relaxed);
    pSlot->Depth.store(cDepth + 1, std::memory_order_release);
}

Stats GetStats() noexcept
{
    static LockOrderAttribution::TrackingHooks s_tracking;
    const bool installed = s_tracking.Installed([] {
        return s_enabled && HookDiagnostics::Get().CaptureStack != nullptr && LockForRead::Installed() &&
               LockForWrite::Installed() && UnlockForRead::Installed() && UnlockForWrite::Installed() && ListDestroyed::Installed();
    });
    // Status is sampled across workers. Read only their atomic depths, never their private entries.
    uint64_t depth = 0;
    const auto count = std::min<size_t>(s_threadCount.load(), std::size(s_threads));
    for (const auto& slot : std::span(s_threads, count))
        depth += slot.Depth.load(std::memory_order_relaxed);
    return {installed, s_edgeCount.load(), s_reportCount.load(), s_tooDeep.load(), s_tableFull.load(), s_tableResets.load(),
            s_stretchOverlap.Seen.load(), s_disabledByRequest, depth};
}

void Forwards(const void* apHook, const void* apEngine) noexcept
{
    auto hook = reinterpret_cast<uintptr_t>(apHook);
    // An incremental link's thunk: jmp rel32 to the body.
    if (*reinterpret_cast<const uint8_t*>(hook) == 0xE9)
        hook += 5 + static_cast<uintptr_t>(static_cast<intptr_t>(*reinterpret_cast<const int32_t*>(hook + 1)));
    const std::scoped_lock _(s_forwardsLock);
    s_forwards.push_back({FunctionStart(hook), FunctionStart(reinterpret_cast<uintptr_t>(apEngine))});
}

ChangedCall::ChangedCall() noexcept
    : m_changed(t_changedCall, true)
{
}

FrameStretch::FrameStretch(uint8_t aStretch) noexcept
    : m_stretch(t_stretch, aStretch)
{
    const uint32_t cMainLoopDepth = t_mainLoopDepth;
    if (aStretch == LockOrderAttribution::kMainLoopTasks)
        ++t_mainLoopDepth;
    if (s_stretchOverlap.Enter(aStretch, cMainLoopDepth))
        spdlog::critical("LockOrder: frame stretches expected apart ran at once ({}): no order is kept apart by the frame from now on",
                         LockOrderAttribution::StretchNames(aStretch));
}

FrameStretch::~FrameStretch() noexcept
{
    if (t_stretch == LockOrderAttribution::kMainLoopTasks)
        --t_mainLoopDepth;
    s_stretchOverlap.Leave(t_stretch);
}

std::vector<std::string> GetOverlaps() noexcept
{
    std::vector<std::string> lines;
    for (const OverlapCount& cCount : s_overlaps)
        if (cCount.Ready.load(std::memory_order_acquire))
            lines.push_back(std::format("{} > {} vs {} > {}: {} asks, {} contended, {} live", FormatAddress(cCount.Callers[0]),
                                        FormatAddress(cCount.Callers[1]), FormatAddress(cCount.Callers[2]), FormatAddress(cCount.Callers[3]),
                                        cCount.Asks.load(), cCount.Contended.load(), cCount.Live.load()));
    return lines;
}

std::vector<std::string> GetReports() noexcept
{
    std::scoped_lock _(s_reportLock);
    return s_reports;
}
} // namespace LockOrder
