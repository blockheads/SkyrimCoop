#include <Actor.h>
#include <Havok/SwingCast.h>
#include <Projectiles/Projectile.h>
#include <ScopedSet.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Combat/Fighting.h>

namespace Coop::Native
{
namespace
{
thread_local Actor* s_swinger{};
}

const Actor* Fighting::Swinger()
{
    return s_swinger;
}

void* Fighting::Swing(void* apActor, Engine::SignatureOf<38628>* apReal)
{
    const ScopedSet scope(s_swinger, static_cast<Actor*>(apActor));
    return apReal(apActor);
}

bool Fighting::Together(Actor* apActor, const TESObjectREFR* apTarget) const
{
    if (!m_riders.load(std::memory_order_relaxed) || !apTarget || apTarget->formType != Actor::Type ||
        apActor == apTarget)
        return false;
    const auto view = Read();
    if (!view)
        return false;
    const auto* target = static_cast<const Actor*>(apTarget);
    const auto* first = view->Find(apActor);
    const auto* other = view->Find(target);
    if (!first || !other || !first->Player() || !other->Player() || !m_canAct())
        return false;
    return CombatCallbacks::RideTogether(first->side, other->side, first->mount, other->mount);
}

bool Fighting::Filter(Actor* apActor, void* apCollector) const
{
    const auto view = Read();
    const auto* rider = view ? view->Find(apActor) : nullptr;
    if (!rider || !rider->Player() || !m_canAct() || !rider->mount)
        return true;
    return GameSwingCast::DropHits(apCollector, [&](const TESObjectREFR& aHit) { return Together(apActor, &aHit); }) >
           0;
}

bool Fighting::Sweep(void* apCollector) const
{
    return !s_swinger || !m_riders.load(std::memory_order_relaxed) || Filter(s_swinger, apCollector);
}

void Fighting::Impact(Projectile* apShot, void* apCollector) const
{
    if (!m_riders.load(std::memory_order_relaxed) || !Active() || !apShot || !m_canAct())
        return;
    const Reference shooter(apShot->hShooter);
    if (shooter.Get())
        (void)Filter(shooter.Get(), apCollector);
}
} // namespace Coop::Native
