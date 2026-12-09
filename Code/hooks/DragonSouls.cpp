#include <DragonSouls.h>

#include <Actor.h>
#include <utility>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>

namespace DragonSouls
{
namespace
{
thread_local bool t_silent = false;

// ActorValueUpdateSinks[133], from Actor::SendActorValueUpdate (38470).
struct SoulSink : Hooks::Detour<38505>
{
    static void Hook(Actor* apActor, uint32_t aValue, float aOld, float aDelta, Actor* apCause)
    {
        if (!t_silent)
            Real(apActor, aValue, aOld, aDelta, apCause);
    }
};

Hooks::Initializer s_hooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<SoulSink>();
});
} // namespace

ScopedSilence::ScopedSilence() noexcept
    : m_set(t_silent, true)
{
}
} // namespace DragonSouls
