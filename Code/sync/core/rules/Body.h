#pragma once
#include <Values/BodyMotion.h>

namespace Coop
{
[[nodiscard]] bool PlacedBody(SubjectId aObject);
[[nodiscard]] bool ValidBody(const BodySample& aSample);
[[nodiscard]] bool ValidSetting(const BodySetting& aSetting);
// A new place with the same command moves the item; it does not repeat SetMotionType.
[[nodiscard]] bool SameCommand(const BodySetting& aLeft, const BodySetting& aRight);
[[nodiscard]] float Dot(BodyRotation aLeft, BodyRotation aRight);
// The rotation a share t of the way from a to b, the short way round.
[[nodiscard]] BodyRotation Blend(BodyRotation a, BodyRotation b, float t);
// How long a released item's last held poses may still play before its own samples move it.
inline constexpr uint64_t kReleaseTailMs = 500;
} // namespace Coop
