#include <fake/FakeKillMoves.h>
#include <utility>

namespace Coop::Tests
{
void FakeKillMoves::Publish(std::shared_ptr<PairCallbacks> aInput, uint64_t aTick, std::span<const ActorSource>,
                            const CopyView&)
{
    input = std::move(aInput);
    tick = aTick;
}

bool FakeKillMoves::OwnsTask(const PendingTask& aTask) const
{
    const auto& target = aTask.target;
    const auto id = target.body.actor;
    const auto it = actors.find(id);
    if (it == actors.end() || it->second.dead)
        return false;
    const auto& current = it->second.key;
    return current.body == target.body && current.world == target.world && current.form == target.form &&
           aTask.process == processes.at(id);
}

void FakeKillMoves::Clear(const PairCallbacks& aInput, bool aReplaced)
{
    if (input.get() == &aInput)
    {
        if (!aReplaced)
            std::erase_if(queued, [this](const auto& row) { return OwnsTask(row.second); });
        input.reset();
        m_selected.clear();
    }
}

PairActor* FakeKillMoves::Resolve(const ActorKey& aKey)
{
    const auto it = actors.find(aKey.body.actor);
    return it != actors.end() && it->second.key == aKey ? &it->second : nullptr;
}

std::optional<PairEligibility> FakeKillMoves::Eligibility(ActorLife aBody) const
{
    const auto it = eligibility.find(aBody.actor);
    const auto actor = actors.find(aBody.actor);
    if (it == eligibility.end() || actor == actors.end() || actor->second.key.body != aBody)
        return {};
    auto facts = it->second;
    facts.key = actor->second.key;
    facts.dead = actor->second.dead;
    return facts;
}

bool FakeKillMoves::Pick(PairCallbacks& aInput, const Attack& aAttack, PairSource aSource)
{
    const auto lead = Eligibility(aAttack.attacker);
    const auto victim = Eligibility(aAttack.victim);
    if (!lead)
        return false;
    const SelectedSwing pick{aAttack, {lead->key, victim ? victim->key : ActorKey{}}, lead->player, lead->copy};
    if (!aInput.Select(pick, aSource, true))
        return false;
    m_selected[aAttack.attacker.actor] = pick;
    auto& actor = actors.at(aAttack.attacker.actor);
    actor.swing = aAttack.swing;
    actor.hit = false;
    // The player's controls retry immediately after 32803 refuses the targeted action.
    if (lead->player && !lead->copy)
        swings.push_back(aAttack);
    return true;
}

std::optional<SwingState> FakeKillMoves::ReadSwing(const Attack& aAttack) const
{
    const auto it = actors.find(aAttack.attacker.actor);
    if (it == actors.end() || it->second.key.body != aAttack.attacker || it->second.swing != aAttack.swing ||
        it->second.hit)
        return {};
    const auto state = swingStates.find(aAttack.attacker.actor);
    if (state != swingStates.end())
        return state->second;
    return SwingState{1, false, it->second.dead, it->second.player};
}

bool FakeKillMoves::WindUp(const Attack& aAttack)
{
    const auto it = m_selected.find(aAttack.attacker.actor);
    if (it == m_selected.end())
        return false;
    const auto& pick = it->second;
    const auto* lead = Resolve(pick.actors.attacker);
    return pick.attack == aAttack && lead && !lead->hit && lead->swing == aAttack.swing &&
           Resolve(pick.actors.victim);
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
    const auto lead = aAttack.attacker.actor;
    PairObservation result{read(lead), read(aAttack.victim.actor), tick};
    if (const auto it = m_selected.find(lead); it != m_selected.end() && result.attacker &&
        (!result.victim || it->second.actors != PairActors{result.attacker->key, result.victim->key}))
        result.attacker->swing = 0;
    return result;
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
    const NativeInstance started{aAction.instance, aAction.actors, aAction.action, aAction.idle};
    lead->instance = started;
    lead->killFlag = true;
    if (!noPartner)
    {
        partner->instance = started;
        partner->struck = false;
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

void FakeKillMoves::PlayKillCam(const NativeInstance& aInstance)
{
    killCams.push_back(aInstance);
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

bool FakeKillMoves::Die(const ActorKey& aVictim, std::optional<ActorLife> aCredit)
{
    auto* actor = Resolve(aVictim);
    if (!actor || refuseDeath)
        return false;
    deaths.push_back(aVictim);
    credits.push_back(aCredit);
    if (!holdDeath)
    {
        // ActionDeath (5DD59) reads BGSSynchronizedAnimationManager::IsInInstance (GetPairedAnimation, cond 313)
        // before deactivating the synchronized instance.
        deathBranch[aVictim.body.actor] = actor->instance ? DeathBranch::Ragdoll : DeathBranch::DeathAnimation;
        if (actor->instance)
        {
            // KillImpl 37896's death action ends a victim's pair; before KillActor, the clip is cut short.
            if (actor->killFlag)
            {
                cutByDeath += !actor->struck;
                actor->killFlag = false;
            }
            const auto current = *actor->instance;
            for (auto& [id, other] : actors)
                if (other.instance == current)
                    other.instance.reset();
        }
    }
    actor->dead = !holdDeath;
    if (actor->dead)
        events[aVictim.body.actor].Begin();
    return true;
}

bool FakeKillMoves::Award(const Fatality& aDeath)
{
    const auto victim = actors.find(aDeath.blow.victim.actor);
    if (refuseAward || victim == actors.end() || victim->second.key.body != aDeath.blow.victim || !victim->second.dead)
        return false;
    awards.push_back(aDeath);
    return true;
}
} // namespace Coop::Tests
