// TESObjectREFR's load hooks: a reference's 3D loading and its end.
#include <BSCore/LockOrder.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <References.h>
#include <GuestNpcs.h>
#include <Functions/References.h>
#include <CharacterCalls.h>
#include <PlayerCharacter.h>

// QueuedReference (QueuedActor, QueuedPlayer...): one 3D load job of TESQueuedHandles (QueueReference 13057).
struct QueuedReference
{
    uint8_t pad0[0x2C0];
    uint32_t refHandle; // 2C0; its model (BackgroundLoad3D 13019) at 2C8
};

static_assert(offsetof(QueuedReference, refHandle) == 0x2C0);

namespace
{
// TESObjectREFR::Load3D (19727; Actor::Load3D 37177 calls it first): a guest's own NPC gets none until the host
// spawns its copy, as a disabled reference (GuestNpcs, actor-ai-and-copies.md). Runs on the loader threads too.
struct Load3D : Hooks::Detour<19727>
{
    static NiAVObject* Hook(TESObjectREFR* apThis, bool aBackground)
    {
        if (GuestNpcs::Session() && apThis->formType == Actor::Type && CharacterCalls::RefuseHeld3D(*static_cast<Actor*>(apThis)))
            return nullptr;
        return Real(apThis, aBackground);
    }
};

// A held NPC's 3D job ended: QueuedReference::End (13023) or Finish (13022). Out of line: the hooks pass through.
__declspec(noinline) static void EndHeldLoad(uint32_t aHandle)
{
    if (GuestNpcs::Session())
        if (auto* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(aHandle)))
            CharacterCalls::FinishLoad3D(*pActor);
}

struct FinishLoad3D : Hooks::Detour<13022>
{
    static uint64_t Hook(QueuedReference* apThis)
    {
        const uint32_t cHandle = apThis->refHandle;
        const uint64_t cResult = Real(apThis);
        EndHeldLoad(cHandle);
        return cResult;
    }
};

struct EndLoad3D : Hooks::Detour<13023>
{
    static uint64_t Hook(QueuedReference* apThis)
    {
        const uint32_t cHandle = apThis->refHandle;
        const uint64_t cResult = Real(apThis);
        EndHeldLoad(cHandle);
        return cResult;
    }
};

Hooks::Initializer s_objectReferenceLoadHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<Load3D>();
        Hooks::Install<FinishLoad3D>();
        Hooks::Install<EndLoad3D>();
        // Every reference's 3D job ends through them: a lock order inside is the engine's (lock-order.md, the Havok
        // world against a reference's extra-data list).
        LockOrder::IgnoreFrames(Hooks::EntryOf<FinishLoad3D>());
        LockOrder::IgnoreFrames(Hooks::EntryOf<EndLoad3D>());
    });
} // namespace
