#pragma once
#include <Values/BodyMotion.h>
#include <copy/CopyTypes.h>

namespace Coop
{
// apFallen names the life whose fall or corpse holds this subject's track.
[[nodiscard]] std::optional<MotionState> DecideEdit(const ActorLife* apFallen, const ActorRole* apActor,
                                                    const MotionState* apTrack, PlayerId aSender, PlayerId aHost,
                                                    const MotionEdit& aEdit);
[[nodiscard]] bool TakesSample(const ActorLife* apFallen, const ActorRole* apActor, const MotionState* apTrack,
                               PlayerId aSender, const ActorSample& aSample);
[[nodiscard]] bool KeepsLastDrive(const MotionState* apTrack, ActorLife aDriver, const ActorSample& aLast);
[[nodiscard]] std::optional<MotionState> OpenFall(const MotionState* apTrack, ActorLife aBody, PlayerId aOwner);
[[nodiscard]] PlayerId WriterOfFall(const ActorLife* apFallen, const MotionState* apTrack, ActorLife aBody,
                                    PlayerId aOwner);
[[nodiscard]] std::optional<MotionState> FollowCorpse(const BodyTrack& aTrack);
[[nodiscard]] std::optional<MotionState> SettleFall(ActorLife aFallen, const MotionState* apTrack, PlayerId aLeaving,
                                                    PlayerId aHost);
[[nodiscard]] MotionState SnapshotMotion(MotionState aTrack);
} // namespace Coop
