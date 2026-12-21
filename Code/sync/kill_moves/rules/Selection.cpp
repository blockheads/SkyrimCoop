#include <algorithm>
#include <core/rules/Location.h>
#include <kill_moves/rules/Selection.h>
#include <party/rules/Activities.h>

namespace Coop
{
namespace
{
bool Ready(WorldId aWorld, const PairActor& aActor, ActorLife aBody)
{
    const auto& key = aActor.key;
    return key.world == aWorld && key.body == aBody && key.registration && key.model && key.graph && !aActor.dead &&
           !aActor.ragdoll && !aActor.knockedDown && aActor.hasClip && !aActor.instance && !aActor.killFlag;
}
} // namespace

bool DeferPair(const Attack& aAttack, PairSource aSource)
{
    const auto& pick = aAttack.selection;
    return aSource == PairSource::Selection && aAttack.swing && pick.action && pick.idle &&
           pick.lead.starts_with("pa_Kill") && !pick.partner.empty();
}

bool CanPair(const PairEligibility& aActor)
{
    return !aActor.dead && (aActor.player || (aActor.processMe && !aActor.playerSummon));
}

bool RefusesOwnAction(bool aCopy, uint32_t aAction)
{
    constexpr uint32_t kActionSneak = 0x13007;
    return aCopy && aAction == kActionSneak;
}

bool EligibleNpc(WorldId aWorld, ActorLife aBody, const std::optional<PairEligibility>& aActor)
{
    return aActor && !aActor->copy && !aActor->player && aActor->key.world == aWorld && aActor->key.body == aBody &&
           aActor->key.registration && aActor->key.model && aActor->key.graph && CanPair(*aActor);
}

PickRefusal RequestRefusal(const PairView& aView, const SelectedSwing& aPick)
{
    using enum PickRefusal;
    const auto& attack = aPick.attack;
    const auto& keys = aPick.actors;
    if (!aView.accepting)
        return NotAccepting;
    if (aPick.copy)
        return Copy;
    if (aPick.player != (attack.attacker == aView.local))
        return NotOwnPlayer;
    if (keys.attacker.world != aView.world || keys.victim.world != aView.world)
        return OtherWorld;
    if (keys.attacker.body != attack.attacker || keys.victim.body != attack.victim)
        return OtherActors;
    if (!keys.attacker.registration || !keys.attacker.model || !keys.attacker.graph)
        return AttackerNotReady;
    if (!keys.victim.registration || !keys.victim.model || !keys.victim.graph)
        return VictimNotReady;
    if (attack.attacker.actor == attack.victim.actor)
        return SelfTarget;
    const bool claimed = std::ranges::any_of(aView.claims, [&](const PairClaim& aClaim) {
        return aClaim.attacker == attack.attacker || aClaim.victim == attack.attacker ||
               aClaim.attacker == attack.victim || aClaim.victim == attack.victim;
    });
    return claimed ? Claimed : None;
}

const char* Describe(PickRefusal aRefusal) noexcept
{
    switch (aRefusal)
    {
    case PickRefusal::None:
        return "requested";
    case PickRefusal::NotAccepting:
        return "not accepting input";
    case PickRefusal::Copy:
        return "the attacker is a copy";
    case PickRefusal::NotOwnPlayer:
        return "not this game's player";
    case PickRefusal::OtherWorld:
        return "another world";
    case PickRefusal::OtherActors:
        return "the keys name other actors";
    case PickRefusal::AttackerNotReady:
        return "the attacker has no registration, model or graph";
    case PickRefusal::VictimNotReady:
        return "the victim has no registration, model or graph";
    case PickRefusal::SelfTarget:
        return "the attacker targets itself";
    case PickRefusal::Claimed:
        return "a pair already claims one of them";
    }
    return "unknown";
}

bool CanRequest(const PairView& aView, const SelectedSwing& aPick)
{
    return RequestRefusal(aView, aPick) == PickRefusal::None;
}

bool KeepSwing(const SwingWindow& aSwing, const std::optional<SwingState>& aState, uint64_t aNow)
{
    // A lost answer cannot hold a save indefinitely even if the animation freezes before HitFrame.
    constexpr uint64_t kGrantWaitMs = 1000;
    if (aSwing.closed || !aState || aState->dead || aState->recoil || aNow < aSwing.requested ||
        aNow - aSwing.requested >= kGrantWaitMs)
        return false;
    // 39004 starts draw, bash or bow. 42810 enters swing, 42814 returns to idle.
    // Only player controls guarantee an immediate retry. An AI pick can still be waiting at idle.
    const auto phase = aState->phase;
    return phase == 1 || phase == 2 || phase == 6 || phase == 8 ||
           (phase == 0 && !aState->player && !aSwing.started);
}

bool CanGrant(PlayerId aSender, const Attack& aAttack, uint64_t aPrevious, const ActorFacts& aAttacker,
              const ActorFacts& aVictim)
{
    return aSender == aAttacker.owner && aAttack.attacker == aAttacker.body && aAttack.victim == aVictim.body &&
           aAttack.swing > aPrevious && DeferPair(aAttack, PairSource::Selection) &&
           CanStartTogether(aAttacker, aVictim);
}

StepResult DecidePairStep(PlayerId aSender, const Pair& aPair, const PairStep& aStep, const ActorFacts& aAttacker,
                          const ActorFacts& aVictim)
{
    const auto& attack = aPair.attack;
    if (aPair.starter != aSender || aPair.id != aStep.pair || attack.swing != aStep.swing ||
        attack.attacker != aStep.attacker || attack.victim != aStep.victim || aAttacker.body != attack.attacker ||
        aVictim.body != attack.victim || aAttacker.use != Claim{Role::Attacker, aPair.id} ||
        aVictim.use != Claim{Role::Victim, aPair.id})
        return StepResult::Ignore;
    if (aStep.phase == PairPhase::Retired)
        return StepResult::Release;
    if (aPair.phase == PairPhase::Playing && aStep.phase == PairPhase::Finishing)
        return StepResult::Finish;
    if (aPair.phase != PairPhase::Starting || aStep.phase != PairPhase::Playing)
        return StepResult::Ignore;
    if (!aAttacker.alive || !aVictim.alive || !ValidLocation(aStep.layout.lead) ||
        !ValidLocation(aStep.layout.partner) || aStep.layout.lead.cell != aStep.layout.partner.cell)
        return StepResult::Release;
    return StepResult::Play;
}

PairPlayback FollowPair(PairPlayback aLocal, PairPhase aHost)
{
    if (aHost != PairPhase::Finishing && aHost != PairPhase::Retired)
        return aLocal;
    if (aLocal == PairPlayback::Waiting)
        return PairPlayback::Skipped;
    return aLocal == PairPlayback::Playing ? PairPlayback::Finishing : aLocal;
}

StartStep DecideStart(WorldId aWorld, const Pair& aPair, const SwingWindow* apSwing, bool aReplay, PlaybackFrame aFrame,
                      const PairObservation& aBefore)
{
    const auto& attack = aPair.attack;
    if (!aReplay && (!apSwing || apSwing->closed || apSwing->attack != attack))
        return StartStep::Refuse;
    if (aReplay && (!aFrame.Due({aPair.layout.tick}) || !aBefore.attacker || !aBefore.victim))
        return StartStep::Wait;
    if (!aBefore.attacker || !aBefore.victim || !Ready(aWorld, *aBefore.attacker, attack.attacker) ||
        !Ready(aWorld, *aBefore.victim, attack.victim))
        return StartStep::Refuse;
    if (!aReplay && (aBefore.attacker->hit || aBefore.attacker->swing != attack.swing))
        return StartStep::Refuse;
    return StartStep::Perform;
}

PairAction PrepareAction(const Pair& aPair, PairActors aActors, bool aReplay, InstanceId aInstance)
{
    const auto& selected = aPair.attack.selection;
    PairAction result{aPair.id,        aActors,          selected.type & 3U,
                      selected.action, selected.idle,    (selected.type & 4U) != 0,
                      selected.lead,   selected.partner, aReplay ? PairSource::Replay : PairSource::Granted};
    result.instance = aInstance;
    result.swing = aPair.attack.swing;
    if (aReplay)
        result.layout = aPair.layout;
    return result;
}

bool AllowSweep(const PairAction& aAction, const Sweep& aSweep)
{
    return aSweep.clear || (aAction.source == PairSource::Replay && aAction.layout && aAction.pair == aSweep.pair &&
                            aAction.actors == aSweep.actors && aAction.layout->partner == aSweep.target);
}

namespace
{
bool MatchesAction(const PairAction& aAction, const NativeInstance& aInstance)
{
    return aInstance.id != InstanceId{} && aInstance.id == aAction.instance && aInstance.actors == aAction.actors &&
           aInstance.action == aAction.action && aInstance.idle == aAction.idle;
}

bool InInstance(const std::optional<PairActor>& aActor, const ActorKey& aKey, const NativeInstance& aInstance)
{
    return aActor && aActor->key == aKey && aActor->instance == aInstance;
}
} // namespace

std::optional<NativeInstance> ResolvePairStart(const PairAction& aAction, const PairObservation& aBefore,
                                               const PairObservation& aAfter, bool aReturned)
{
    if (!aReturned || !aBefore.attacker || !aBefore.victim || aBefore.attacker->instance || aBefore.victim->instance ||
        !aAfter.attacker || !aAfter.victim || !aAfter.attacker->instance ||
        aAfter.attacker->instance != aAfter.victim->instance || !aAfter.attacker->killFlag ||
        !aAfter.victim->killFlag || aBefore.attacker->key != aAfter.attacker->key ||
        aBefore.victim->key != aAfter.victim->key || aAfter.attacker->key != aAction.actors.attacker ||
        aAfter.victim->key != aAction.actors.victim || !MatchesAction(aAction, *aAfter.attacker->instance))
        return {};
    return aAfter.attacker->instance;
}

std::optional<NativeInstance> StartedHalf(const PairAction& aAction, const PairObservation& aAfter)
{
    // A failed native call can leave just one participant attached.
    const auto& lead = aAfter.attacker;
    if (lead && lead->key == aAction.actors.attacker && lead->instance && MatchesAction(aAction, *lead->instance))
        return lead->instance;
    const auto& partner = aAfter.victim;
    if (partner && partner->key == aAction.actors.victim && partner->instance &&
        MatchesAction(aAction, *partner->instance))
        return partner->instance;
    return {};
}

bool StillPaired(const NativeInstance& aInstance, const PairObservation& aSeen)
{
    return InInstance(aSeen.attacker, aInstance.actors.attacker, aInstance) &&
           InInstance(aSeen.victim, aInstance.actors.victim, aInstance);
}

bool CanRestore(const PairActor& aBefore, const std::optional<PairActor>& aCurrent)
{
    return aCurrent && aCurrent->key == aBefore.key && !aCurrent->instance;
}

PairExit DecidePairExit(const NativeInstance& aInstance, const PairObservation& aSeen)
{
    if (InInstance(aSeen.attacker, aInstance.actors.attacker, aInstance))
        return PairExit::Lead;
    if (InInstance(aSeen.victim, aInstance.actors.victim, aInstance))
        return PairExit::Partner;
    return PairExit::Done;
}

bool HoldsForClip(const NativeInstance& aInstance, const PairObservation& aSeen, bool aRetired, bool aBlowLanded)
{
    // The blow is the clip's KillActor, or its KillMoveEnd (38614, clears the kill flag) when it has none.
    if (aRetired && !aBlowLanded)
        return false;
    return aSeen.victim && InInstance(aSeen.victim, aInstance.actors.victim, aInstance) && aSeen.victim->killFlag &&
           !aSeen.victim->struck;
}
bool PlaysKillCam(bool aStarter, bool aLocalAttacker)
{
    return aStarter && aLocalAttacker;
}
} // namespace Coop
