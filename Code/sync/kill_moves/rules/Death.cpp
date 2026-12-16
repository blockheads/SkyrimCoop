#include <algorithm>
#include <core/rules/Location.h>
#include <kill_moves/rules/Death.h>

namespace Coop
{
bool SuppressContact(const NativeInstance& aPlaying, const Contact& aContact)
{
    return !aContact.before && aContact.after && aContact.instance == aPlaying &&
           aContact.listener == aPlaying.actors.victim;
}

namespace
{
bool FromClip(const QueuedKill& aTask, ActorLife aAttacker, ActorLife aVictim)
{
    const auto& actors = aTask.instance.actors;
    return aTask.task != TaskId{} && aTask.instance.id != InstanceId{} &&
           aTask.killer == aAttacker && aTask.victim == aVictim &&
           actors.attacker.body == aAttacker && actors.victim.body == aVictim &&
           actors.attacker.world == actors.victim.world &&
           (aTask.origin == Origin::ClipKill || aTask.origin == Origin::EndKill);
}
} // namespace

bool PermitTask(const PairView& aView, const QueuedKill& aTask)
{
    const auto claim = std::ranges::find(aView.claims, aTask.pair, &PairClaim::pair);
    return claim != aView.claims.end() && claim->mayKill && claim->instance == aTask.instance &&
           aTask.instance.actors.victim.world == aView.world && FromClip(aTask, claim->attacker, claim->victim);
}

bool MatchesTask(const Pair& aPair, const NativeInstance& aStarted, const QueuedKill& aTask)
{
    return aTask.pair == aPair.id && aTask.instance == aStarted &&
           FromClip(aTask, aPair.attack.attacker, aPair.attack.victim);
}

std::optional<Blow> ResolveBlow(const Pair& aPair, const NativeInstance& aStarted, const QueuedKill& aTask,
                                const KillDelivery& aDelivery)
{
    if (!MatchesTask(aPair, aStarted, aTask) || aDelivery.world != aStarted.actors.victim.world ||
        aDelivery.task != aTask.task || aDelivery.victim != aTask.victim || !aDelivery.aliveBefore ||
        aDelivery.aliveAfter || aDelivery.place.cell == SubjectId{})
        return {};
    return Blow{aPair.id, aTask.killer, aTask.victim, {aTask.victim, {}, aDelivery.tick, aDelivery.place}};
}

KillQueueStep DecideQueuedKill(const KillQuery& aKill)
{
    const auto& pair = aKill.victimPair;
    if (aKill.origin && aKill.clipDeath && pair && (!aKill.ended || aKill.finishing) && aKill.together &&
        aKill.killerPair == pair && pair->actors == PairActors{aKill.killer, aKill.victim})
        return KillQueueStep::Track;
    return aKill.guarded ? KillQueueStep::Refuse : KillQueueStep::Native;
}

HoldRelease DecideHoldRelease(const DeathHold& aHold)
{
    if (!aHold.count)
        return HoldRelease::None;
    if (aHold.copy && aHold.active)
        return HoldRelease::End;
    // An inline 38614 dispatch or confirmed playback can precede the clip's own release.
    return aHold.prepared && !aHold.heldBefore && aHold.killMove && !aHold.active && aHold.count == 1
               ? HoldRelease::Drop
               : HoldRelease::None;
}

bool AllowsClipDeath(const Pair& aPair, PlayerId aLocal)
{
    return aPair.starter == aLocal;
}

std::optional<bool> RestoredClipDeath(const PairRun& aRun, PlayerId aLocal)
{
    const auto& victim = aRun.before.victim;
    if (!victim || !AllowsClipDeath(aRun.pair, aLocal) || (!aRun.releasing && aRun.pair.phase != PairPhase::Retired))
        return {};
    return victim->clipDeath;
}

bool ConfirmsDeath(PlayerId aSender, const Pair& aPair, const ActorFacts& aVictim)
{
    return aSender == aVictim.owner && aVictim.body == aPair.attack.victim &&
           aVictim.use == Claim{Role::Victim, aPair.id};
}

bool OwesDeath(bool aConfirmed, const ActorFacts& aVictim)
{
    return aConfirmed && aVictim.alive;
}

std::optional<ActorLife> DeathAfterLeaving(const Pair& aPair, bool aConfirmed, ActorLife aGone)
{
    if (!aConfirmed || aGone != aPair.attack.attacker)
        return {};
    return aPair.attack.victim;
}

DeathStep DecideDeathPlayback(WorldId aWorld, ActorLife aVictim, bool aSubmitted,
                              const std::optional<PairActor>& aSeen)
{
    if (!aSeen || aSeen->key.world != aWorld || aSeen->key.body != aVictim || !aSeen->key.registration)
        return DeathStep::Wait;
    if (aSeen->dead)
        return DeathStep::Done;
    return aSubmitted ? DeathStep::Wait : DeathStep::Die;
}

std::optional<Fatality> AcceptBlow(PlayerId aSender, const Pair& aPair, const ActorFacts& aAttacker,
                                   const ActorFacts& aVictim, const Blow& aBlow)
{
    if (aPair.phase != PairPhase::Playing && aPair.phase != PairPhase::Finishing)
        return {};
    if (aSender != aPair.starter || aPair.id != aBlow.pair || !aVictim.alive ||
        aAttacker.body != aPair.attack.attacker || aBlow.attacker != aAttacker.body ||
        aVictim.body != aPair.attack.victim || aBlow.victim != aVictim.body ||
        aAttacker.use != Claim{Role::Attacker, aPair.id} || aVictim.use != Claim{Role::Victim, aPair.id})
        return {};
    if (aBlow.fall.body != aVictim.body || !ValidLocation(aBlow.fall.place))
        return {};

    Fatality event{aBlow, aSender};
    if (aAttacker.player && !aVictim.player)
        event.reward = aSender;
    return event;
}

std::optional<ActorLife> NativeCredit(ActorLife aKiller, ActorLife aVictim, ActorLife aLocal, bool aVictimPlayer)
{
    if (aKiller == aLocal || aVictim == aLocal || aVictimPlayer)
        return {};
    return aKiller;
}
} // namespace Coop
