#pragma once
#include <core/rules/Playback.h>
#include <kill_moves/PairTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool DeferPair(const Attack& aAttack, PairSource aSource);
[[nodiscard]] bool CanRequest(const PairView& aView, const SelectedSwing& aPick);
[[nodiscard]] PairPickStep JudgePick(const PairView* apView, const SelectedSwing& aPick, PairSource aSource,
                                     bool aCanAct);
[[nodiscard]] bool CanPair(const PairEligibility& aActor);
// No native reader means there is no loaded body to refuse.
[[nodiscard]] bool MayTakeRole(bool aNative, bool aAccepting, WorldId aWorld, const ActorFacts& aActor,
                               const std::optional<PairEligibility>& aSeen);
[[nodiscard]] bool CanEnterPair(const PairBody& aBody);
[[nodiscard]] bool EligibleNpc(WorldId aWorld, ActorLife aBody, const std::optional<PairEligibility>& aActor);
[[nodiscard]] bool KeepSwing(const SwingWindow& aSwing, const std::optional<SwingState>& aState, uint64_t aNow);
[[nodiscard]] bool ReplacesSwing(const SwingWindow* apCurrent, const Attack& aAttack);
[[nodiscard]] SwingWindow OpenSwing(const Attack& aAttack, bool aWoundUp, uint64_t aNow);
[[nodiscard]] SwingWindow FollowSwing(SwingWindow aSwing, const std::optional<SwingState>& aState, uint64_t aNow);
[[nodiscard]] bool ClosesSwing(const SwingWindow& aSwing, const OrdinaryHit& aHit);
[[nodiscard]] bool AdmitsSwing(const SwingMark& aMark, const Attack& aAttack, bool aTargetPresent);
[[nodiscard]] bool SwingStillOpen(const SwingMark& aMark, uint64_t aSwing);
// The host numbers swings per attacker's life. A refused selection still uses its number up.
[[nodiscard]] bool CountsSwing(PlayerId aSender, const Attack& aAttack, const ActorFacts& aAttacker, uint64_t aLast);
[[nodiscard]] bool CanGrant(PlayerId aSender, const Attack& aAttack, uint64_t aPrevious, const ActorFacts& aAttacker,
                            const ActorFacts& aVictim);
[[nodiscard]] StepResult DecidePairStep(PlayerId aSender, const Pair& aPair, const PairStep& aStep,
                                        const ActorFacts& aAttacker, const ActorFacts& aVictim);
[[nodiscard]] PairPlayback FollowPair(PairPlayback aLocal, PairPhase aHost);
[[nodiscard]] PairClaim ClaimPair(const PairRun& aRun, PlayerId aLocal, const PairAction* apStarting);
[[nodiscard]] bool PublishesClaim(const PairRun& aRun);
[[nodiscard]] FinishStep DecideFinish(const PairRun& aRun, PlayerId aLocal);
[[nodiscard]] bool CanRelease(const PairRun& aRun, PlayerId aLocal, bool aPendingKill);
[[nodiscard]] bool TriesStart(const PairRun& aRun, PlayerId aLocal, bool aAccepting);
[[nodiscard]] StartStep DecideStart(WorldId aWorld, const Pair& aPair, const SwingWindow* apSwing, bool aReplay,
                                    PlaybackFrame aFrame, const PairObservation& aBefore);
[[nodiscard]] PairAction PrepareAction(const Pair& aPair, PairActors aActors, bool aReplay, InstanceId aInstance);
[[nodiscard]] bool AllowSweep(const PairAction& aAction, const Sweep& aSweep);
[[nodiscard]] std::optional<NativeInstance> ResolvePairStart(const PairAction& aAction, const PairObservation& aBefore,
                                                             const PairObservation& aAfter, bool aReturned);
[[nodiscard]] std::optional<NativeInstance> StartedHalf(const PairAction& aAction, const PairObservation& aAfter);
[[nodiscard]] bool StillPaired(const NativeInstance& aInstance, const PairObservation& aSeen);
[[nodiscard]] bool CanRestore(const PairActor& aBefore, const std::optional<PairActor>& aCurrent);
[[nodiscard]] bool RestrictsLocal(const Attack& aAttack, ActorLife aLocal);
[[nodiscard]] bool LeavesFirstPerson(const PairCamera& aCamera);
[[nodiscard]] bool Undoes(RestoreStep aStep, const RestoreFacts& aFacts);
[[nodiscard]] PairExit DecidePairExit(const NativeInstance& aInstance, const PairObservation& aSeen);
} // namespace Coop
