#include <fake/FakeKillMoves.h>
#include <utility>

namespace Coop::Tests
{
PairActor* FakeKillMoves::Resolve(const ActorKey& aKey)
{
    const auto it = actors.find(aKey.body.actor);
    return it != actors.end() && it->second.key == aKey ? &it->second : nullptr;
}

void FakeKillMoves::WindUp(const Attack& aAttack)
{
    swings.push_back(aAttack);
    auto& actor = At(aAttack.attacker);
    actor.swing = aAttack.swing;
    actor.hit = false;
}

PairObservation FakeKillMoves::Observe(const Attack& aAttack) const
{
    const auto read = [this](SubjectId aId) -> std::optional<PairActor> {
        if (!actors.contains(aId))
            return {};
        auto actor = actors.at(aId);
        actor.place = positions.at(aId);
        return actor;
    };
    return {read(aAttack.attacker.actor), read(aAttack.victim.actor), tick};
}

void FakeKillMoves::AllowClipDeath(const ActorKey& aVictim, bool aAllow)
{
    if (auto* actor = Resolve(aVictim))
        actor->clipDeath = aAllow;
}

void FakeKillMoves::SetGraphRandom(const ActorKey& aActor, uint32_t aRandom)
{
    if (auto* actor = Resolve(aActor))
        actor->random = aRandom;
}

bool FakeKillMoves::PerformGrantedPair(const PairAction& aAction, const PairSweep& aSweep)
{
    calls.push_back(aAction);
    auto* lead = Resolve(aAction.actors.attacker);
    auto* partner = Resolve(aAction.actors.victim);
    if (!lead || !partner)
        return false;
    if (lead->instance || partner->instance)
        return lead->instance == partner->instance;
    if (aAction.layout)
    {
        positions[lead->key.body.actor] = aAction.layout->lead;
        positions[partner->key.body.actor] = aAction.layout->partner;
    }
    Sweep sweep{aAction.pair, aAction.actors, positions.at(partner->key.body.actor), !blocked};
    if (otherSweep)
        ++sweep.target.x;
    if (!aSweep.Clear(sweep))
        return false;
    const NativeInstance started{InstanceId{++instance}, aAction.actors, aAction.action, aAction.idle};
    lead->instance = started;
    lead->killFlag = true;
    if (!noPartner)
    {
        partner->instance = started;
        partner->killFlag = !missingFlag;
    }
    if (const auto callback = std::exchange(nested, {}))
        callback();
    return !fail;
}

void FakeKillMoves::RestrictPlayer(const NativeInstance& aInstance)
{
    if (auto* target = Resolve(aInstance.actors.victim))
    {
        ++restrictions;
        target->controls = 0;
        target->camera = 7;
    }
}

void FakeKillMoves::StopHalf(const ActorKey& aActor, InstanceId aInstance)
{
    auto* actor = Resolve(aActor);
    if (!actor || !actor->instance || actor->instance->id != aInstance)
        return;
    stopped.push_back(aActor);
    const auto current = *actor->instance;
    actor->instance.reset();
    if (stopBoth)
        for (auto& [id, other] : actors)
            if (other.instance == current)
                other.instance.reset();
}

void FakeKillMoves::Restore(const PairActor& aBefore, InstanceId, bool aRestorePosition)
{
    if (auto* actor = Resolve(aBefore.key))
    {
        actor->controls = aBefore.controls;
        actor->camera = aBefore.camera;
        actor->random = aBefore.random;
        actor->killFlag = aBefore.killFlag;
        if (aRestorePosition)
            positions[aBefore.key.body.actor] = aBefore.place;
        if (restored)
            restored(aBefore.key.body);
    }
}

void FakeKillMoves::Die(const ActorKey& aVictim)
{
    if (auto* actor = Resolve(aVictim))
    {
        deaths.push_back(aVictim);
        actor->dead = true;
    }
}

void FakeKillMoves::Award(const Fatality& aDeath)
{
    awards.push_back(aDeath);
}
} // namespace Coop::Tests
