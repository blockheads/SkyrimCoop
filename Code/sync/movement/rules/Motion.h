#pragma once
#include <Values/PairedAction.h>
#include <copy/CopyTypes.h>
#include <movement/MovementTypes.h>
#include <span>

namespace Coop
{
[[nodiscard]] uint64_t SampleInterval(const ActorRecord* apActor, const Location& aPlace,
                                      std::span<const Location> aPlayers, bool aActive);
[[nodiscard]] std::optional<MovementReport> RecordMovement(ActorLife aBody, PlayerId aHere, const MotionState* apTrack,
                                                           const std::optional<MovementReport>& aLast,
                                                           const Location& aPlace, uint64_t aNow,
                                                           uint64_t aInterval = 16, std::optional<bool> aJump = {});
[[nodiscard]] std::optional<MovementReport> RecordFall(PlayerId aHere, const MotionState& aTrack,
                                                       const std::optional<MovementReport>& aLast,
                                                       const Location& aPlace, uint64_t aNow);
[[nodiscard]] std::optional<MotionState> RestoreMotion(const ActorRole& aActor, const MotionState& aSaved,
                                                       PlayerId aHost);
[[nodiscard]] std::optional<MotionState> DecideDrag(const MotionState* apTrack, const ActorRole* apDragger,
                                                    PlayerId aSender, const BodyDrag& aRequest);
[[nodiscard]] std::optional<MotionState> RestBody(const MotionState* apTrack, PlayerId aSender, PlayerId aHost,
                                                  const MotionEdit& aEdit);
[[nodiscard]] std::optional<MotionState> DecideMotion(const ActorRole* apActor, const MotionState* apTrack,
                                                      PlayerId aSender, const MotionEdit& aEdit);
[[nodiscard]] std::optional<MotionState> DecideHandoff(const ActorRole* apActor, const ActorRole* apDriver,
                                                       const MotionState* apTrack, PlayerId aHost, PlayerId aSender,
                                                       const Handoff& aChange);
[[nodiscard]] bool AcceptMotion(const MotionState* apTrack, const MotionState& aState);
[[nodiscard]] bool AcceptSample(const MotionState* apTrack, PlayerId aSender, const ActorSample& aPoint);
[[nodiscard]] bool CanMove(const ActorRole* apActor, ActorLife aBody);
[[nodiscard]] std::optional<MotionState> EndDrive(const MotionState& aTrack, ActorLife aLeaving, PlayerId aHost);
[[nodiscard]] bool PlaceFall(const MotionState& aState, PlayerId aHere, bool aPending);
[[nodiscard]] bool PlaceOnReceipt(const MotionState* apPrevious, const MotionState& aNew, PlayerId aHere);
[[nodiscard]] bool ArrivesAt(const Location& aFrom, const Location& aTo);
[[nodiscard]] bool Reached(const Location& aSeen, const Location& aGoal);
[[nodiscard]] Location Interpolate(const ActorSample& aFirst, const ActorSample& aSecond, uint64_t aTick);
[[nodiscard]] TravelStep DecideStep(WorldId aWorld, PlayerId aHere, const MotionState& aTrack,
                                    const Representation* apRow, const std::optional<Controller>& aSeen,
                                    const Location& aTarget, bool aJump);
} // namespace Coop
