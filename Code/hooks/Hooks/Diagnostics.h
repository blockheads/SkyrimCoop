#pragma once

#include <cstddef>
#include <cstdint>

struct _CONTEXT;
struct GameHeap;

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

// The allocator hooks forward all three operations together. A guarded block can be both resized and freed.
struct Allocator
{
    void* (*allocate)(GameHeap*, size_t, size_t, bool);
    void (*release)(GameHeap*, void*, bool);
    void* (*resize)(GameHeap*, void*, size_t, uint32_t, bool);
};

struct Heap
{
    void* (*allocate)(const Allocator&, GameHeap*, size_t, size_t, bool) = nullptr;
    void (*release)(const Allocator&, GameHeap*, void*, bool) = nullptr;
    void* (*resize)(const Allocator&, GameHeap*, void*, size_t, uint32_t, bool) = nullptr;
    void (*Explain)(const char* acpWhere, uintptr_t aAddress) noexcept = nullptr;
};

void Set(const Services& acServices, const Heap& acHeap) noexcept;
[[nodiscard]] const Services& Get() noexcept;
[[nodiscard]] const Heap& HeapOf() noexcept;
} // namespace HookDiagnostics
