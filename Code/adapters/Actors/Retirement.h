#pragma once

namespace Coop::Native
{
// Keep the form discoverable through 19801. Queuing 37267 then deleting it leaves the
// movement controller without an actor when task 80 runs (docs/re/systems/copy-lifecycle.md).
template <class ActorRef> bool DeleteSpawned(ActorRef& aActor)
{
    if (!aActor.IsTemporary() || aActor.IsDeleted())
        return true;
    if (!aActor.IsDisabled())
        aActor.DisableNow();
    return aActor.IsDeleted() || (aActor.IsDisabled() && aActor.SetDelete(true));
}
} // namespace Coop::Native
