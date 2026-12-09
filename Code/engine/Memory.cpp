#include <HookSwitch.h>
#include <Hooks/Diagnostics.h>

#include <Memory.h>
#include <ExActor.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <Functions/Core.h>

#pragma optimize("", off)

struct GameHeap
{
    static GameHeap* Get()
    {
        POINTER_SKYRIMSE(GameHeap, s_gameHeap, 400188);

        return s_gameHeap.Get();
    }
};

ActorExtension* ExtensionOf(Actor& aActor) noexcept
{
    ActorExtension* pExtension = nullptr;
    if (aActor.formType == Actor::Type && &aActor != PlayerCharacter::Get())
        pExtension = static_cast<ExActor*>(&aActor);
    else if (&aActor == PlayerCharacter::Get())
        pExtension = static_cast<ExPlayerCharacter*>(&aActor);

    if (pExtension)
        pExtension->EnsureCurrent();
    return pExtension;
}

namespace
{
struct FormAllocate : Hooks::Detour<68115>
{
    static void* Hook(GameHeap* apThis, size_t aSize, size_t aAlignment, bool aAligned)
    {
        switch (aSize)
        {
        case sizeof(Actor): aSize = sizeof(ExActor); break;
        case sizeof(PlayerCharacter): aSize = sizeof(ExPlayerCharacter); break;
        default: break;
        }

        void* pPointer = HookDiagnostics::HeapOn() ? HookDiagnostics::HeapOf().GuardAllocate(aSize) : nullptr;
        if (!pPointer)
            pPointer = Real(apThis, aSize, aAlignment, aAligned);

        if (!pPointer)
            return nullptr;

        ActorExtension* pExtension = nullptr;

        switch (aSize)
        {
        case sizeof(ExActor): pExtension = static_cast<ActorExtension*>(static_cast<ExActor*>(pPointer)); break;
        case sizeof(ExPlayerCharacter): pExtension = static_cast<ActorExtension*>(static_cast<ExPlayerCharacter*>(pPointer)); break;
        default: break;
        }

        if (pExtension)
        {
            new (pExtension) ActorExtension;
        }

        if (HookDiagnostics::HeapOn())
            HookDiagnostics::HeapOf().OnAllocate(pPointer, aSize);

        return pPointer;
    }
};

// Only hooked with the heap history on (Code/plugin/HeapHistory.h); our own frees always come through here.
struct FormFree : Hooks::Detour<68117>
{
    static void Hook(GameHeap* apThis, void* apPtr, bool aAligned)
    {
        if (apPtr && HookDiagnostics::HeapOn())
        {
            if (HookDiagnostics::HeapOf().DoubleFree(apPtr))
                return;
            HookDiagnostics::HeapOf().OnFree(apPtr);
            if (HookDiagnostics::HeapOf().GuardFree(apPtr))
                return;
            if (HookDiagnostics::HeapOf().Quarantine(apPtr, aAligned))
            {
                void* pEvicted = nullptr;
                bool evictedAligned = false;
                while (HookDiagnostics::HeapOf().TakeEvicted(pEvicted, evictedAligned))
                    Real(apThis, pEvicted, evictedAligned);
                return;
            }
        }
        Real(apThis, apPtr, aAligned);
    }
};

// Only hooked with the heap guard on: the engine's own cannot size a guarded block.
struct FormReallocate : Hooks::Detour<68116>
{
    static void* Hook(GameHeap* apThis, void* apOld, size_t aSize, uint32_t aAlignment, bool aAligned)
    {
        const size_t cOldSize = apOld ? HookDiagnostics::HeapOf().GuardedSize(apOld) : 0;
        if (!cOldSize)
            return Real(apThis, apOld, aSize, aAlignment, aAligned); // 68116 calls 68115 and 68117: our hooks
        if (!aSize)
            return nullptr; // as the engine's: a zero size allocates nothing and keeps the old block
        void* pNew = ::FormAllocate::Hook(apThis, aSize, aAlignment, aAligned);
        if (pNew)
            std::memcpy(pNew, apOld, std::min(aSize, cOldSize));
        ::FormFree::Hook(apThis, apOld, aAligned);
        return pNew;
    }
};

Hooks::Initializer s_memoryHooks(
    []
    {
        const HookGate cGate(__FILE__);

        Hooks::Install<FormAllocate>();
        if (HookDiagnostics::HeapOn())
        {
            Hooks::Install<FormFree>();
            Hooks::Install<FormReallocate>();
        }
        else
        {
            // Called with heap history off too (FormReallocate).
            Hooks::ResolveOnly<FormFree>();
            Hooks::ResolveOnly<FormReallocate>();
        }
    });
} // namespace

// The engine's own allocate and free: our allocator hooks above run inside when installed.
void* Memory::Allocate(const size_t aSize) noexcept
{
    ENGINE_FUNCTION(s_allocate, 68115);
    return s_allocate(GameHeap::Get(), aSize, 0, false);
}

void Memory::Free(void* apData) noexcept
{
    ENGINE_FUNCTION(s_free, 68117);
    s_free(GameHeap::Get(), apData, false);
}

#pragma optimize("", on)
