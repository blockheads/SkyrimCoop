#pragma once
#include <Values/BodyMotion.h>
#include <optional>
#include <physics/BodyTypes.h>

namespace Coop
{
// A world script keyframed a loose item (SetMotionType 4) and holds it where it put it (a weapon rack's MoveToNode).
// The host's game sends that place, and its parts' node places, with the setting: a keyframed body has no dynamic
// part to read or track, and a part that fell before the keyframe keeps its node where it fell (a hive's bottom).
[[nodiscard]] bool SamePlace(const ObjectPose& aA, const ObjectPose& aB);
// Parts are compared when both games list the same number; another model's parts are not.
[[nodiscard]] bool SamePose(const KeyframedPose& aA, const KeyframedPose& aB);
// The host's pose to send now: only for a keyframed setting, no player's track on it, and a pose that changed.
[[nodiscard]] std::optional<KeyframedPose> PlaceToSend(const BodySetting& aSent, bool aTracked,
                                                       const std::optional<KeyframedPose>& aHere);
// A script's keyframe holds across a new 3D (MoveTo_Impl 56626 disables and enables the reference) that is still
// keyframed; any other new 3D gets what the engine restored.
[[nodiscard]] bool KeepsKeyframe(uint32_t aMotion, bool aKeyframedNow);
// Whether this game puts its keyframed item and its parts at the host's pose.
[[nodiscard]] bool PlaceHere(const BodySetting& aSetting, const std::optional<KeyframedPose>& aHere);
} // namespace Coop
