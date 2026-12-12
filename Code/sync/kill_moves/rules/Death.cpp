#include <core/rules/Location.h>
#include <kill_moves/rules/Death.h>

namespace Coop
{
bool SuppressContact(const NativeInstance& aPlaying, const Contact& aContact)
{
    return !aContact.before && aContact.after && aContact.instance == aPlaying &&
           aContact.listener == aPlaying.actors.victim;
}

bool MatchesTask(const Pair& aPair, const NativeInstance& aStarted, const QueuedKill& aTask)
{
    return aTask.task != TaskId{} && aTask.pair == aPair.id && aTask.instance == aStarted &&
           aTask.killer == aPair.attack.attacker && aTask.victim == aPair.attack.victim &&
           (aTask.origin == Origin::ClipKill || aTask.origin == Origin::EndKill);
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

DeathStep DecideDeathPlayback(WorldId aWorld, ActorLife aVictim, const std::optional<PairActor>& aSeen)
{
    if (!aSeen || aSeen->key.world != aWorld || aSeen->key.body != aVictim || !aSeen->key.registration)
        return DeathStep::Wait;
    return aSeen->dead ? DeathStep::Done : DeathStep::Die;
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

std::optional<ActorLife> NativeCredit(const QueuedKill& aTask, ActorLife aLocal, bool aStarter)
{
    if (!aStarter || aTask.killer == aLocal || aTask.victim == aLocal || aTask.victimPlayer)
        return {};
    return aTask.killer;
}
} // namespace Coop
