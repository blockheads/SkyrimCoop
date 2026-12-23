#pragma once
#include <Values/BodyMotion.h>
#include <optional>
#include <physics/BodyTypes.h>

namespace Coop
{
// A script's keyframed item (SetMotionType 4) has no dynamic part to track, so the host sends its place and its parts'
// node places with the setting.
[[nodiscard]] bool SamePlace(const ObjectPose& aA, const ObjectPose& aB);
// Parts are compared when both games list the same number; another model's parts are not.
[[nodiscard]] bool SamePose(const KeyframedPose& aA, const KeyframedPose& aB);
// The host's pose to send now: only for a keyframed setting, no player's track on it, and a pose that changed.
[[nodiscard]] std::optional<KeyframedPose> PlaceToSend(const BodySetting& aSent, bool aTracked,
                                                       const std::optional<KeyframedPose>& aHere);
// MoveTo_Impl (56626) gives a script's keyframed item a new 3D, at once or later, keyframed still or dynamic. Another
// motion ends with its 3D, and so does the setting of an item a player took.
[[nodiscard]] SettingStep AfterNew3D(uint32_t aMotion, bool aKeyframed, bool aDynamic, bool aTaken);
// Whether this game puts its keyframed item and its parts at the host's pose.
[[nodiscard]] bool PlaceHere(const BodySetting& aSetting, const std::optional<KeyframedPose>& aHere);
// A stranded item returns to where it stood and stays keyframed until the ground it fell to is loaded. A guest leaves
// alone what the host's setting holds keyframed.
[[nodiscard]] StrandedStep NextStep(const StrandedItem& aItem, bool aHostHolds);
} // namespace Coop
