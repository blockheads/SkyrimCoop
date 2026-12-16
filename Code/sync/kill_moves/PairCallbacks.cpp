#include <algorithm>
#include <kill_moves/PairCallbacks.h>
#include <kill_moves/rules/Death.h>
#include <kill_moves/rules/Selection.h>

namespace Coop
{
bool PairCallbacks::Select(const SelectedSwing& aPick, PairSource aSource, bool aCanAct)
{
    const auto view = Read();
    const auto step = JudgePick(view.get(), aPick, aSource, aCanAct);
    if (step == PairPickStep::Request)
        Post(aPick);
    return step != PairPickStep::Native;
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
    return {true, NativeCredit(aTask.killer, aTask.victim, view->local, aTask.victimPlayer)};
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

bool PairCallbacks::AdmitsSwing(const SwingMark& aMark, const Attack& aAttack, bool aTargetPresent)
{
    return Coop::AdmitsSwing(aMark, aAttack, aTargetPresent);
}

bool PairCallbacks::SwingStillOpen(const SwingMark& aMark, uint64_t aSwing)
{
    return Coop::SwingStillOpen(aMark, aSwing);
}

bool PairCallbacks::CanEnterPair(const PairBody& aBody)
{
    return Coop::CanEnterPair(aBody);
}

bool PairCallbacks::LeavesFirstPerson(const PairCamera& aCamera)
{
    return Coop::LeavesFirstPerson(aCamera);
}

bool PairCallbacks::Undoes(RestoreStep aStep, const RestoreFacts& aFacts)
{
    return Coop::Undoes(aStep, aFacts);
}

HoldRelease PairCallbacks::Release(const DeathHold& aHold)
{
    return DecideHoldRelease(aHold);
}

KillQueueStep PairCallbacks::Queue(const KillQuery& aKill)
{
    return DecideQueuedKill(aKill);
}
} // namespace Coop
