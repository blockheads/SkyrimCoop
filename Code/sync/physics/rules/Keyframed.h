#pragma once
#include <Values/BodyMotion.h>
#include <optional>

namespace Coop
{
// A world script keyframed a loose item (SetMotionType 4) and holds it where it put it (a weapon rack's MoveToNode).
// The host's game sends that place with the setting; a keyframed body has no dynamic part to read or track.
[[nodiscard]] bool SamePlace(const ObjectPose& aA, const ObjectPose& aB);
// The host's place to send now: only for a keyframed setting, no player's track on it, and a place that changed.
[[nodiscard]] std::optional<ObjectPose> PlaceToSend(const BodySetting& aSent, bool aTracked,
                                                    const std::optional<ObjectPose>& aHere);
// A script's keyframe holds across a new 3D (MoveTo_Impl 56626 disables and enables the reference) that is still
// keyframed; any other new 3D gets what the engine restored.
[[nodiscard]] bool KeepsKeyframe(uint32_t aMotion, bool aKeyframedNow);
// Whether this game puts its keyframed item at the host's place.
[[nodiscard]] bool PlaceHere(const BodySetting& aSetting, const std::optional<ObjectPose>& aHere);
} // namespace Coop
