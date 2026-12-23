#pragma once
#include <Values/BodyMotion.h>
#include <Values/ActorMotion.h>
#include <copy/CopyTypes.h>
#include <movement/MovementTypes.h>
#include <span>

namespace Coop
{
[[nodiscard]] RideHeightResult RideHeight(float aX, float aY, float aZ, const Location& aGoal, bool aStopped);
// A copy collides as its owner does, but never in its own seat: Skyrim keeps that capsule off (40063, 39912).
[[nodiscard]] Location PlaceFor(const Location& aTarget, const Controller& aSeen);
[[nodiscard]] bool LeavingSeat(const PassengerSeat& aSeat, ActorLife aRider, const Location& aPlace, uint64_t aNow);
[[nodiscard]] uint64_t SampleInterval(const ActorRecord* apActor, const Location& aPlace,
                                      std::span<const Location> aPlayers, bool aActive);
[[nodiscard]] std::optional<MovementReport> RecordMovement(ActorLife aBody, PlayerId aHere, const MotionState* apTrack,
                                                           const std::optional<MovementReport>& aLast,
                                                           const Location& aPlace, uint64_t aNow,
                                                           uint64_t aInterval = 16, std::optional<bool> aJump = {});
[[nodiscard]] std::optional<MovementReport> RecordFall(PlayerId aHere, const MotionState& aTrack,
                                                       const std::optional<MovementReport>& aLast,
                                                       const Location& aPlace, uint64_t aNow, bool aIndoors);
[[nodiscard]] std::optional<MotionState> RestoreMotion(const ActorRole& aActor, const MotionState& aSaved,
                                                       PlayerId aHost);
[[nodiscard]] std::optional<MotionState> RestBody(const MotionState* apTrack, PlayerId aSender, PlayerId aHost,
                                                  const MotionEdit& aEdit, bool aIndoors);
[[nodiscard]] std::optional<MotionState> DecideMotion(const ActorRole* apActor, const MotionState* apTrack,
                                                      PlayerId aSender, const MotionEdit& aEdit,
                                                      bool aIndoors);
[[nodiscard]] std::optional<MotionState> DecideHandoff(const ActorRole& aHorse, const ActorRole& aDriver,
                                                       const MotionState& aTrack);
[[nodiscard]] bool AcceptMotion(const MotionState* apTrack, const MotionState& aState);
[[nodiscard]] bool AcceptSample(const MotionState* apTrack, PlayerId aSender, const ActorSample& aPoint,
                                bool aIndoors);
[[nodiscard]] bool CanMove(const ActorRole* apActor, ActorLife aBody);
[[nodiscard]] std::optional<MotionState> EndDrive(const MotionState& aTrack, ActorLife aLeaving, PlayerId aHost);
// An attacker's copy cannot slide to its mark itself (63050): it goes where its living owner does.
[[nodiscard]] bool FollowsInPair(const MotionState& aTrack, PlayerId aHere, bool aDead);
[[nodiscard]] bool PlaceFall(const MotionState& aState, PlayerId aHere, bool aPending);
[[nodiscard]] bool PlaceOnReceipt(const MotionState* apPrevious, const MotionState& aNew, PlayerId aHere);
// aBorder: the two cells are outdoor neighbours here (MovementPort::Borders).
[[nodiscard]] PlaceCall CallFor(const Location& aFrom, const Location& aTo, bool aBorder, bool aModel);
[[nodiscard]] bool ArrivesAt(const Location& aFrom, const Location& aTo, bool aBorder = false);
// A fallen copy stands where it lay. The walk before its fall ended somewhere else.
[[nodiscard]] std::optional<MotionState> StandUp(const MotionState* apTrack, PlayerId aHere, const BodySample& aStanding);
[[nodiscard]] bool Reached(const Location& aSeen, const Location& aGoal);
[[nodiscard]] bool StoppedRide(const Location& aPrevious, const Location& aGoal);
// A copy is drawn where Skyrim has it now, which 37618 changes on entering high process after our placement: it
// stands there once the live body is this model's, has its controller, and Motion would not place it again.
// Only a cell this game holds builds a controller (37171): elsewhere no fit can come, and its place is final.
[[nodiscard]] bool StandsAt(const std::optional<Controller>& aSeen, const ActorKey& aKey, const Location& aTarget,
                            bool aBorder, bool aHeld);
[[nodiscard]] Location Interpolate(const ActorSample& aFirst, const ActorSample& aSecond, uint64_t aTick);
[[nodiscard]] TravelStep DecideStep(WorldId aWorld, PlayerId aHere, const MotionState& aTrack,
                                    const Representation* apRow, const std::optional<Controller>& aSeen,
                                    const Location& aTarget, bool aJump, bool aBorder);
} // namespace Coop
