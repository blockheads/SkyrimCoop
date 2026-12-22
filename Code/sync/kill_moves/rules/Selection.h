#pragma once
#include <core/rules/Playback.h>
#include <kill_moves/PairTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool DeferPair(const Attack& aAttack, PairSource aSource);
[[nodiscard]] PickRefusal RequestRefusal(const PairView& aView, const SelectedSwing& aPick);
[[nodiscard]] bool CanRequest(const PairView& aView, const SelectedSwing& aPick);
[[nodiscard]] bool CanPair(const PairEligibility& aActor);
// A copy's stance is its owner's. Its own upkeep (37348) finds no reason to sneak and would stand it up.
[[nodiscard]] bool RefusesOwnAction(bool aCopy, uint32_t aAction);
[[nodiscard]] bool EligibleNpc(WorldId aWorld, ActorLife aBody, const std::optional<PairEligibility>& aActor);
[[nodiscard]] bool KeepSwing(const SwingWindow& aSwing, const std::optional<SwingState>& aState, uint64_t aNow);
[[nodiscard]] bool CanGrant(PlayerId aSender, const Attack& aAttack, uint64_t aPrevious, const ActorFacts& aAttacker,
                            const ActorFacts& aVictim);
[[nodiscard]] StepResult DecidePairStep(PlayerId aSender, const Pair& aPair, const PairStep& aStep,
                                        const ActorFacts& aAttacker, const ActorFacts& aVictim);
[[nodiscard]] PairPlayback FollowPair(PairPlayback aLocal, PairPhase aHost);
[[nodiscard]] StartStep DecideStart(WorldId aWorld, const Pair& aPair, const SwingWindow* apSwing, bool aReplay,
                                    PlaybackFrame aFrame, const PairObservation& aBefore);
[[nodiscard]] PairAction PrepareAction(const Pair& aPair, PairActors aActors, bool aReplay, InstanceId aInstance);
[[nodiscard]] bool AllowSweep(const PairAction& aAction, const Sweep& aSweep);
[[nodiscard]] std::optional<NativeInstance> ResolvePairStart(const PairAction& aAction, const PairObservation& aBefore,
                                                             const PairObservation& aAfter, bool aReturned);
[[nodiscard]] std::optional<NativeInstance> StartedHalf(const PairAction& aAction, const PairObservation& aAfter);
// Skyrim's own pick (40574) shows the player's kill move through the kill cam on that player's game alone.
[[nodiscard]] bool PlaysKillCam(bool aStarter, bool aLocalAttacker);
[[nodiscard]] bool StillPaired(const NativeInstance& aInstance, const PairObservation& aSeen);
[[nodiscard]] bool CanRestore(const PairActor& aBefore, const std::optional<PairActor>& aCurrent);
[[nodiscard]] PairExit DecidePairExit(const NativeInstance& aInstance, const PairObservation& aSeen);
// A game that follows the starter keeps its synchronized instance until its victim clip reaches its blow,
// and kills a confirmed victim while IsInInstance is still set (GetPairedAnimation cond 313) before restoring.
[[nodiscard]] PairFinish DecidePairFinish(const NativeInstance& aInstance, const PairObservation& aSeen, bool aRetired,
                                          bool aBlowLanded, bool aDeathPending);
} // namespace Coop
