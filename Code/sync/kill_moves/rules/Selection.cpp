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
    return key.world == aWorld && key.body == aBody && key.registration && key.model && key.graph && aActor.hasClip &&
           CanEnterPair({aActor.dead, aActor.knockedDown, aActor.ragdoll, aActor.instance.has_value(),
                         aActor.killFlag});
}
} // namespace

bool DeferPair(const Attack& aAttack, PairSource aSource)
{
    const auto& pick = aAttack.selection;
    return aSource == PairSource::Selection && aAttack.swing && pick.action && pick.idle &&
           pick.lead.starts_with("pa_Kill") && !pick.partner.empty();
}

PairPickStep JudgePick(const PairView* apView, const SelectedSwing& aPick, PairSource aSource, bool aCanAct)
{
    if (!apView || !DeferPair(aPick.attack, aSource))
        return PairPickStep::Native;
    // During travel or exit refuse the paired action even before the input closes.
    if (!aCanAct)
        return PairPickStep::Refuse;
    if (!apView->accepting)
        return PairPickStep::Native;
    // Refusing 32803 lets player controls start the ordinary swing immediately.
    return CanRequest(*apView, aPick) ? PairPickStep::Request : PairPickStep::Refuse;
}

bool CanEnterPair(const PairBody& aBody)
{
    return !aBody.dead && !aBody.knockedDown && !aBody.ragdoll && !aBody.paired && !aBody.killMove;
}

bool CanPair(const PairEligibility& aActor)
{
    return !aActor.dead && (aActor.player || (aActor.processMe && !aActor.playerSummon));
}

bool EligibleNpc(WorldId aWorld, ActorLife aBody, const std::optional<PairEligibility>& aActor)
{
    return aActor && !aActor->copy && !aActor->player && aActor->key.world == aWorld && aActor->key.body == aBody &&
           aActor->key.registration && aActor->key.model && aActor->key.graph && CanPair(*aActor);
}

bool MayTakeRole(bool aNative, bool aAccepting, WorldId aWorld, const ActorFacts& aActor,
                 const std::optional<PairEligibility>& aSeen)
{
    if (!aNative)
        return true;
    return aAccepting && (aActor.player || EligibleNpc(aWorld, aActor.body, aSeen));
}

bool CanRequest(const PairView& aView, const SelectedSwing& aPick)
{
    const auto& attack = aPick.attack;
    const auto& keys = aPick.actors;
    if (!aView.accepting || aPick.copy || (aPick.player != (attack.attacker == aView.local)) ||
        keys.attacker.world != aView.world || keys.victim.world != aView.world ||
        keys.attacker.body != attack.attacker || keys.victim.body != attack.victim ||
        !keys.attacker.registration || !keys.attacker.model || !keys.attacker.graph || !keys.victim.registration ||
        !keys.victim.model || !keys.victim.graph || attack.attacker.actor == attack.victim.actor)
        return false;
    return std::ranges::none_of(aView.claims, [&](const PairClaim& aClaim) {
        return aClaim.attacker == attack.attacker || aClaim.victim == attack.attacker ||
               aClaim.attacker == attack.victim || aClaim.victim == attack.victim;
    });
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

bool ReplacesSwing(const SwingWindow* apCurrent, const Attack& aAttack)
{
    return !apCurrent || apCurrent->attack.attacker != aAttack.attacker || apCurrent->attack.swing < aAttack.swing;
}

SwingWindow OpenSwing(const Attack& aAttack, bool aWoundUp, uint64_t aNow)
{
    return {aAttack, !aWoundUp, aNow};
}

SwingWindow FollowSwing(SwingWindow aSwing, const std::optional<SwingState>& aState, uint64_t aNow)
{
    if (aSwing.closed)
        return aSwing;
    aSwing.closed = !KeepSwing(aSwing, aState, aNow);
    aSwing.started |= aState && aState->phase;
    return aSwing;
}

bool ClosesSwing(const SwingWindow& aSwing, const OrdinaryHit& aHit)
{
    return aSwing.attack.attacker == aHit.attacker && aSwing.attack.swing == aHit.swing;
}

bool AdmitsSwing(const SwingMark& aMark, const Attack& aAttack, bool aTargetPresent)
{
    return aMark.id == aAttack.swing && !aMark.hit && !aMark.admitted && aMark.target.body == aAttack.victim &&
           aTargetPresent;
}

bool SwingStillOpen(const SwingMark& aMark, uint64_t aSwing)
{
    return aMark.id == aSwing && aMark.admitted && !aMark.hit;
}

bool CountsSwing(PlayerId aSender, const Attack& aAttack, const ActorFacts& aAttacker, uint64_t aLast)
{
    return aSender == aAttacker.owner && aAttack.attacker == aAttacker.body && aAttack.swing > aLast;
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

namespace
{
bool OwnsGraphs(const PairRun& aRun)
{
    return aRun.playback == PairPlayback::Playing || aRun.playback == PairPlayback::Finishing;
}
} // namespace

bool PublishesClaim(const PairRun& aRun)
{
    return aRun.pair.phase != PairPhase::Retired || OwnsGraphs(aRun);
}

PairClaim ClaimPair(const PairRun& aRun, PlayerId aLocal, const PairAction* apStarting)
{
    const auto& pair = aRun.pair;
    const bool mayKill = pair.phase != PairPhase::Retired && !aRun.releasing && pair.starter == aLocal;
    PairClaim claim{pair.id, pair.attack.attacker, pair.attack.victim, mayKill, aRun.instance, OwnsGraphs(aRun)};
    // Only the matching native registrations can present this token during the call.
    if (apStarting && apStarting->pair == pair.id)
    {
        claim.instance = NativeInstance{apStarting->instance, apStarting->actors, apStarting->action, apStarting->idle};
        claim.ownsGraphs = true;
    }
    return claim;
}

FinishStep DecideFinish(const PairRun& aRun, PlayerId aLocal)
{
    if (aRun.playback != PairPlayback::Playing)
        return FinishStep::Ignore;
    return aRun.pair.starter == aLocal && aRun.pair.phase != PairPhase::Retired ? FinishStep::Report
                                                                                 : FinishStep::Finish;
}

bool CanRelease(const PairRun& aRun, PlayerId aLocal, bool aPendingKill)
{
    return aRun.playback == PairPlayback::Restored && aRun.pair.starter == aLocal && !aRun.releasing &&
           aRun.pair.phase != PairPhase::Retired && !aPendingKill;
}

bool TriesStart(const PairRun& aRun, PlayerId aLocal, bool aAccepting)
{
    // The starter plays the host's grant. Everyone else waits for the layout it played.
    const auto due = aRun.pair.starter == aLocal ? PairPhase::Starting : PairPhase::Playing;
    return aAccepting && aRun.playback == PairPlayback::Waiting && !aRun.awaitingNotice && !aRun.releasing &&
           aRun.pair.phase == due;
}

bool RestrictsLocal(const Attack& aAttack, ActorLife aLocal)
{
    return aAttack.victim == aLocal;
}

bool LeavesFirstPerson(const PairCamera& aCamera)
{
    return aCamera.sameTarget && aCamera.firstPerson;
}

bool RestoreFacts::Inspect(RestoreStep aStep) const
{
    switch (aStep)
    {
    case RestoreStep::Clip:
        return prepared && scene;
    case RestoreStep::Random:
        return seeded;
    case RestoreStep::KillMove:
        return prepared && !killedBefore;
    case RestoreStep::Killer:
        return prepared;
    case RestoreStep::Camera:
        return prepared && firstPersonBefore && scene;
    case RestoreStep::Position:
        return prepared && failed;
    }
    return false;
}

bool Undoes(RestoreStep aStep, const RestoreFacts& aFacts)
{
    if (!aFacts.Inspect(aStep))
        return false;
    switch (aStep)
    {
    case RestoreStep::Clip:
        return aFacts.inClip;
    case RestoreStep::Random:
        return true;
    case RestoreStep::KillMove:
        return aFacts.killMove;
    case RestoreStep::Killer:
        return aFacts.killerAssigned && !aFacts.dead;
    case RestoreStep::Camera:
        return aFacts.player && !aFacts.dead && aFacts.camera.sameTarget && aFacts.camera.thirdPerson;
    case RestoreStep::Position:
        return !aFacts.dead && aFacts.sameCell;
    }
    return false;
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
} // namespace Coop
