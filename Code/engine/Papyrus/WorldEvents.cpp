#include <Papyrus/WorldEvents.h>

#include <BSCore/LockOrder.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Misc/BSScript.h>
#include <Papyrus/GuestScripts.h>
#include <scripts/OwnEvents.h>
#include <scripts/PartyNatives.h>
#include <Papyrus/PlayerNativeCalls.h>
#include <scripts/SystemQuests.h>
#include <core/RunningGame.h>

#include <atomic>
#include <Functions/Misc.h>

namespace WorldEvents
{
namespace
{
std::atomic<bool> s_delivered{true};

constexpr uint32_t cPlayerFormId = OwnEvents::kThisPlayer;

// Whether this game's own player or UI caused the event (OwnEvents::IsOwnEvent): its scripts then run here.
bool IsOwnEvent(uint64_t aHandle, const BSFixedString& acEvent, const void* apCaller) noexcept
{
    const char* cpEvent = acEvent.AsAscii();
    const OwnEvents::SentEvent cEvent{aHandle, cpEvent ? cpEvent : "", RunningGame::IsScriptExtenderCode(apCaller)};
    // A system quest is every game's own (docs/design/system-quests.md).
    const auto cOwnQuest = [](uint32_t aQuest) { return PlayerNatives::IsOwnQuest(aQuest) || SystemQuests::Is(aQuest); };
    return OwnEvents::IsOwnEvent(cEvent, cOwnQuest, GuestScripts::RegisteredBy);
}

// Internal::VirtualMachine::SendEvent (104800, vtable slot 0x24, SKSE's QueueEvent): every event to a handle's
// scripts; RelayEvent (54033) sends a reference's event to its aliases and magic effects through it too.
struct SendEvent : Hooks::Detour<104800>
{
    static void Hook(void* apThis, uint64_t aHandle, const BSFixedString& acEvent, void* apArguments)
    {
        const bool cFromNative = GuestScripts::InNative() || GuestScripts::NativeGuest();
        const void* cpCaller = _ReturnAddress();
        switch (OwnEvents::Deliver(!s_delivered.load(std::memory_order_relaxed), PartyNatives::InSession(), cFromNative,
                                   [&] { return IsOwnEvent(aHandle, acEvent, cpCaller); }))
        {
        case OwnEvents::Delivery::kRun: return Real(apThis, aHandle, acEvent, apArguments);
        case OwnEvents::Delivery::kAsThisPlayer:
        {
            // What its scripts start or register runs for this game's player too.
            const GuestScripts::ScopedCause _(cPlayerFormId);
            return Real(apThis, aHandle, acEvent, apArguments);
        }
        case OwnEvents::Delivery::kDrop: return; // a guest: the host's game runs the world's scripts
        }
    }
};

Hooks::Initializer s_hooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<SendEvent>();
        // Passes every script event through (trigger events under the Havok world lock): their lock orders are the engine's.
        LockOrder::IgnoreFrames(Hooks::EntryOf<SendEvent>());
    });
} // namespace

void SetDelivered(bool aOn) noexcept
{
    s_delivered.store(aOn, std::memory_order_relaxed);
}
} // namespace WorldEvents
