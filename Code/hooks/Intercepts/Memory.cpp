#include <Functions/Core.h>
#include <HookSwitch.h>
#include <Hooks/Diagnostics.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>

namespace Hooks
{
namespace
{
const HookDiagnostics::Allocator& Original();

struct FormAllocate : Detour<68115>
{
    using Detour<68115>::Real;
    static constexpr bool kRecorded = false;
    static void* Hook(GameHeap* apHeap, size_t aSize, size_t aAlignment, bool aAligned)
    {
        return HookDiagnostics::HeapOf().allocate(Original(), apHeap, aSize, aAlignment, aAligned);
    }
};

struct FormFree : Detour<68117>
{
    using Detour<68117>::Real;
    static constexpr bool kRecorded = false;
    static void Hook(GameHeap* apHeap, void* apBlock, bool aAligned)
    {
        HookDiagnostics::HeapOf().release(Original(), apHeap, apBlock, aAligned);
    }
};

struct FormReallocate : Detour<68116>
{
    using Detour<68116>::Real;
    static constexpr bool kRecorded = false;
    static void* Hook(GameHeap* apHeap, void* apBlock, size_t aSize, uint32_t aAlignment, bool aAligned)
    {
        return HookDiagnostics::HeapOf().resize(Original(), apHeap, apBlock, aSize, aAlignment, aAligned);
    }
};

const HookDiagnostics::Allocator& Original()
{
    static constexpr HookDiagnostics::Allocator calls{&FormAllocate::Real, &FormFree::Real, &FormReallocate::Real};
    return calls;
}

Initializer s_hooks([] {
    const HookGate gate(__FILE__);
    if (!HookDiagnostics::HeapOf().allocate)
        return;
    Install<FormFree>();
    Install<FormReallocate>();
    Install<FormAllocate>();
});
} // namespace
} // namespace Hooks
