#include <algorithm>
#include <kill_moves/PairCallbacks.h>
#include <kill_moves/rules/Death.h>
#include <kill_moves/rules/Selection.h>

namespace Coop
{
bool PairCallbacks::Refuses(bool aCopy, uint32_t aAction)
{
    return RefusesOwnAction(aCopy, aAction);
}

bool PairCallbacks::Select(const SelectedSwing& aPick, PairSource aSource, bool aCanAct)
{
    const auto view = Read();
    if (!view || !DeferPair(aPick.attack, aSource))
        return false;
    // Returning false passes through to native 32803. During travel or exit refuse
    // the paired action even when the serial game has not seen the input close yet.
    if (!aCanAct)
        return true;
    if (!view->accepting)
        return false;
    if (CanRequest(*view, aPick))
        Post(aPick);
    // Refusing 32803 lets player controls start the ordinary swing immediately.
    return true;
}

PickRefusal PairCallbacks::Refusal(const SelectedSwing& aPick) const
{
    const auto view = Read();
    return view ? RequestRefusal(*view, aPick) : PickRefusal::NotAccepting;
}

void PairCallbacks::Hit(ActorLife aAttacker, uint64_t aSwing)
{
    Post(OrdinaryHit{aAttacker, aSwing});
}

bool PairCallbacks::Protected(ActorLife aVictim) const
{
    const auto view = Read();
    return view && std::ranges::find(view->claims, aVictim, &PairClaim::victim) != view->claims.end();
}

bool PairCallbacks::OwnsGraph(const ActorKey& aActor) const
{
    const auto* view = Published();
    return view && std::ranges::any_of(view->claims, [&](const PairClaim& aClaim) {
        if (!aClaim.ownsGraphs || !aClaim.instance)
            return false;
        const auto& actors = aClaim.instance->actors;
        return actors.attacker == aActor || actors.victim == aActor;
    });
}

bool PairCallbacks::Suppress(const Contact& aContact) const
{
    const auto view = Read();
    return view && std::ranges::any_of(view->claims, [&](const PairClaim& aClaim) {
        return aClaim.ownsGraphs && aClaim.instance && SuppressContact(*aClaim.instance, aContact);
    });
}

bool PairCallbacks::Reaches(const ClipBlow& aSignal) const
{
    return Read() && ReachesBlow(aSignal);
}

bool PairCallbacks::Eligible(const PairEligibility& aActor) const
{
    const auto view = Read();
    return view && view->accepting && aActor.key.world == view->world && CanPair(aActor);
}

KillPermission PairCallbacks::Queued(const QueuedKill& aTask)
{
    const auto view = Read();
    if (!view || !Post(aTask))
        return {};
    return {true, StarterCredit(aTask.killer, aTask.victim, view->local, aTask.victimPlayer, aTask.victimCopy)};
}

bool PairCallbacks::Permitted(const QueuedKill& aTask) const
{
    const auto view = Read();
    return view && PermitTask(*view, aTask);
}

void PairCallbacks::Delivered(KillDelivery aDelivery)
{
    if (const auto view = Read(); view && aDelivery.world == view->world)
        Post(aDelivery);
}

void PairCallbacks::Cancelled(CancelKill aJob)
{
    if (const auto view = Read(); view && aJob.world == view->world)
        Post(aJob);
}

void PairCallbacks::Ended(PairEnded aEnd)
{
    if (const auto view = Read(); view && aEnd.instance.actors.victim.world == view->world)
        Post(aEnd);
}
} // namespace Coop
