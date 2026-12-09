#pragma once

#include <utility>

// Null-safe steps of the casting hooks (ActorMagicCaster, MagicTarget, Projectile).
namespace CastingSafety
{
// The actor's extension through its ExtensionOf (found by argument-dependent lookup), null for no actor.
template <class TActor> auto ExtensionOf(TActor* apActor) noexcept
{
    return apActor ? ExtensionOf(*apActor) : nullptr;
}

template <class Caster, class Spell> Spell* SpellFor(Caster& aCaster, Spell* apSpell) noexcept
{
    return apSpell ? apSpell : aCaster.pCurrentSpell;
}

// Keep the native launch result even when it failed or its deferred projectile cannot yet be resolved.
template <class Handle, class Resolve, class Notify>
Handle* WithProjectile(Handle* apResult, Resolve&& aResolve, Notify&& aNotify)
{
    if (apResult)
        if (auto* pProjectile = std::forward<Resolve>(aResolve)(apResult->handle.iBits))
            std::forward<Notify>(aNotify)(pProjectile);
    return apResult;
}
} // namespace CastingSafety
