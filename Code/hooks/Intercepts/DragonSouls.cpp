#include <Intercepts/DragonSouls.h>

#include <Actor.h>
#include <Functions/Actor.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <VersionDb.h>
#include <atomic>
#include <utility>

namespace DragonSouls
{
namespace
{
thread_local bool t_silent = false;
std::atomic<Quiet> s_quiet;

// ActorValueUpdateSinks[133], from Actor::SendActorValueUpdate (38470).
struct SoulSink : Hooks::Detour<38505>
{
    static void Hook(Actor* apActor, uint32_t aValue, float aOld, float aDelta, Actor* apCause)
    {
        const auto quiet = s_quiet.load();
        if (!t_silent && (!quiet || !quiet()))
            Real(apActor, aValue, aOld, aDelta, apCause);
    }
};

Hooks::Initializer s_hooks([] { Hooks::Install<SoulSink>(); });
} // namespace

void SetQuiet(Quiet aQuiet)
{
    s_quiet.store(aQuiet);
}

ScopedSilence::ScopedSilence() noexcept : m_set(t_silent, true)
{
}
} // namespace DragonSouls
