#include <Actor.h>
#include <characters/ActorHeadUpdateEvent.h>
#include <Forms/TESNPC.h>
#include <HookSwitch.h>
#include <Hooks/CallSite.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>
#include <core/World.h>

#include <utility>

namespace
{
using TUpdateHeadState = uint64_t(TESNPC*, Actor*, NiAVObject*);

// TESNPC::UpdateHeadState (24724): the tail of every head attach (TESNPC 24732, 24740, 24741) and of worn changes
// (24725). Hooked at its five calls, not its prologue, which po3_FEC copies raw (re/systems/hook-coexistence.md).
VersionDbPtr<uint8_t> s_initWornOn3D(24725);
VersionDbPtr<uint8_t> s_attachHead(24732);
VersionDbPtr<uint8_t> s_npc24740(24740);
VersionDbPtr<uint8_t> s_npc24741(24741);

struct CallSite
{
    VersionDbPtr<uint8_t>* pFunction;
    uint32_t Offset; // the same on 1.7.104 and 1.6.1170
};
const CallSite cCallSites[] = {
    {&s_initWornOn3D, 0x2EB}, {&s_attachHead, 0x169}, {&s_npc24740, 0x4E8}, {&s_npc24740, 0x562}, {&s_npc24741, 0x104}};
TUpdateHeadState* s_realUpdateHeadState[std::size(cCallSites)]{};

// Queued: queued head loads can finish off the main thread.
template <size_t I> uint64_t HookUpdateHeadState(TESNPC* apNpc, Actor* apActor, NiAVObject* apRoot)
{
    const uint64_t cResult = s_realUpdateHeadState[I](apNpc, apActor, apRoot);
    if (apActor)
        World::Runner().Trigger(ActorHeadUpdateEvent{apActor->formID});
    return cResult;
}

// Calls what the site called: 24724, or a hook another plugin put there first (skee64 at 24725's and 24732's).
template <size_t I> void HookCallSite()
{
    uint8_t* pSite = cCallSites[I].pFunction->Get() + cCallSites[I].Offset;
    if (!Hooks::CallTarget(pSite))
    {
        spdlog::error("HeadEvents: no call to UpdateHeadState at call site {}: head updates there go unseen", I);
        return;
    }
    Hooks::SwapCall(pSite, s_realUpdateHeadState[I], &HookUpdateHeadState<I>);
    // skee64 writes two of these sites at its load too, which may come after ours.
    Hooks::FunctionHookManager::GetInstance().AddCallSite(pSite, reinterpret_cast<void**>(&s_realUpdateHeadState[I]),
                                                          "HookUpdateHeadState");
}

template <size_t... I> void HookCallSites(std::index_sequence<I...>)
{
    (HookCallSite<I>(), ...);
}

Hooks::Initializer s_headHooks(
    []()
    {
        const HookGate cGate(__FILE__);
        HookCallSites(std::make_index_sequence<std::size(cCallSites)>());
    });
} // namespace
