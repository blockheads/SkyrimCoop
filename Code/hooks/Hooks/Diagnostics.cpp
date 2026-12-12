#include <Hooks/Diagnostics.h>

namespace
{
HookDiagnostics::Services s_services;
HookDiagnostics::Heap s_heap;
} // namespace

void HookDiagnostics::Set(const Services& acServices, const Heap& acHeap) noexcept
{
    s_services = acServices;
    s_heap = acHeap;
}

const HookDiagnostics::Services& HookDiagnostics::Get() noexcept
{
    return s_services;
}

const HookDiagnostics::Heap& HookDiagnostics::HeapOf() noexcept
{
    return s_heap;
}
