#include <DragonSouls.h>

#include <Actor.h>
#include <utility>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>

namespace DragonSouls
{
namespace
{
thread_local bool t_silent = false;

// ActorValueUpdateSinks[133], from Actor::SendActorValueUpdate (38470).
Hooks::TrampolineOf<38505> RealSoulSink;

void HookSoulSink(Actor* apActor, uint32_t aValue, float aOld, float aDelta, Actor* apCause)
{
    if (!t_silent)
        RealSoulSink(apActor, aValue, aOld, aDelta, apCause);
}

Hooks::Initializer s_hooks([] {
    const HookGate cGate(__FILE__);
    HOOK_ID(38505, RealSoulSink, HookSoulSink);
});
} // namespace

ScopedSilence::ScopedSilence() noexcept
    : m_set(t_silent, true)
{
}
} // namespace DragonSouls
