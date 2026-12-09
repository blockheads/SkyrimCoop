#pragma once

#include <cstddef>
#include <cstdint>

struct _CONTEXT;

// The plugin's crash, hang and heap diagnostics as our hooks reach them (the lock order watch, the allocator hooks):
// set by the plugin at start-up, before any hook is installed (Plugin::InstallHooks). Each one unset is off.
namespace HookDiagnostics
{
struct Services
{
    // CrashHandler::CaptureStack: this thread's return addresses past aSkip callers.
    int (*CaptureStack)(void** apFrames, int aMaxFrames, int aSkip) noexcept = nullptr;
    // CrashHandler::SetHangDiagnostic and SetSpinLockWait: extra state a hang dump logs.
    void (*SetHangDiagnostic)(void (*apDiagnostic)()) noexcept = nullptr;
    void (*SetSpinLockWait)(uint64_t aFunction, uint64_t (*apLockOfFrame)(const _CONTEXT& acFrame)) noexcept = nullptr;
};

// HeapHistory, as the allocator hooks (Memory.cpp) call it: see Code/plugin/HeapHistory.h.
struct Heap
{
    bool (*Start)() noexcept = nullptr;
    void (*OnAllocate)(const void* apBlock, size_t aSize) noexcept = nullptr;
    void (*OnFree)(const void* apBlock) noexcept = nullptr;
    bool (*DoubleFree)(const void* apBlock) noexcept = nullptr;
    bool (*Quarantine)(void* apBlock, bool aAligned) noexcept = nullptr;
    bool (*TakeEvicted)(void*& apBlock, bool& aAligned) noexcept = nullptr;
    void* (*GuardAllocate)(size_t aSize) noexcept = nullptr;
    size_t (*GuardedSize)(const void* apBlock) noexcept = nullptr;
    bool (*GuardFree)(void* apBlock) noexcept = nullptr;
    void (*Explain)(const char* acpWhere, uintptr_t aAddress) noexcept = nullptr;
};

void Set(const Services& acServices, const Heap& acHeap) noexcept;
[[nodiscard]] const Services& Get() noexcept;
// The heap's history is on (Heap::Start): the allocator hooks call the rest only then.
[[nodiscard]] bool HeapOn() noexcept;
[[nodiscard]] const Heap& HeapOf() noexcept;
} // namespace HookDiagnostics
