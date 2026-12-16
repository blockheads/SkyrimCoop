#pragma once

#include <cstddef>
#include <cstdint>

// A short history per intercepted function keeps frequent calls from evicting rare ones.
namespace Breadcrumbs
{
// One of our hooks ran (Hooks::SetHookObserver): its name and first argument (the object a
// member hook runs on), described as it is now.
void RecordHook(const char* acpHookName, const void* apFirstArgument) noexcept;
// Into the log, oldest first, times relative to now. Safe to call from the crash handler.
void Dump() noexcept;
// Calls per hook so far (the profiler's call rates): up to aCapacity, returns how many.
size_t Totals(const char** apWhat, uint64_t* apTotal, size_t aCapacity) noexcept;
} // namespace Breadcrumbs
