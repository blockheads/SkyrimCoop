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

bool ReachesBlow(const ClipBlow& aSignal)
{
    return aSignal.playing && aSignal.victimPair.id != InstanceId{} && aSignal.killerPair == aSignal.victimPair &&
           aSignal.victimPair.actors == PairActors{aSignal.killer, aSignal.victim};
}

std::optional<Blow> ResolveBlow(const Pair& aPair, const NativeInstance& aStarted, const QueuedKill& aTask,
                                const KillDelivery& aDelivery)
{
    if (!MatchesTask(aPair, aStarted, aTask) || aDelivery.world != aStarted.actors.victim.world ||
        aDelivery.task != aTask.task || aDelivery.victim != aTask.victim || !aDelivery.aliveBefore ||
        aDelivery.aliveAfter)
        return {};
    return Blow{aPair.id, aTask.killer, aTask.victim, {aTask.victim, {}, aDelivery.tick, aDelivery.place}};
}

DeathStep DecideDeathPlayback(WorldId aWorld, ActorLife aVictim, bool aSubmitted,
                              const std::optional<PairActor>& aSeen)
{
    if (!aSeen || aSeen->key.world != aWorld || aSeen->key.body != aVictim || !aSeen->key.registration)
        return DeathStep::Wait;
    if (aSeen->dead)
        return DeathStep::Done;
    // A victim still in its pair's kill move would lose its clip's KillActor: KillImpl 37896 ends the pair.
    // KillMoveEnd (38614) clears the flag, for a wolf a second after its blow; a pair cut short ends the instance.
    if (aSubmitted || (aSeen->instance && aSeen->killFlag && !aSeen->struck))
        return DeathStep::Wait;
    return DeathStep::Die;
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
    // The sender's own NPC died by its native kill with its player as killer: that already counted the statistic.
    if (aAttacker.player && !aVictim.player && aVictim.owner != aSender)
        event.reward = aSender;
    return event;
}

std::optional<ActorLife> NativeCredit(ActorLife aKiller, ActorLife aVictim, ActorLife aLocal, bool aVictimPlayer)
{
    if (aKiller == aLocal || aVictim == aLocal || aVictimPlayer)
        return {};
    return aKiller;
}

std::optional<ActorLife> StarterCredit(ActorLife aKiller, ActorLife aVictim, ActorLife aLocal, bool aVictimPlayer,
                                       bool aVictimCopy)
{
    // This game owns the victim: its native kill is the real death, killer included (37896 writes it to +0x108).
    if (!aVictimCopy && !aVictimPlayer && aKiller != ActorLife{} && aKiller != aVictim)
        return aKiller;
    return NativeCredit(aKiller, aVictim, aLocal, aVictimPlayer);
}

std::optional<ActorLife> PlaybackCredit(ActorLife aKiller, ActorLife aVictim, ActorLife aLocal, bool aVictimPlayer)
{
    if (aKiller == ActorLife{} || aKiller == aLocal || aKiller == aVictim)
        return {};
    if (aVictimPlayer && aLocal != ActorLife{} && aVictim == aLocal)
        return aKiller;
    return NativeCredit(aKiller, aVictim, aLocal, aVictimPlayer);
}
} // namespace Coop
