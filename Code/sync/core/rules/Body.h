#pragma once
#include <Values/BodyMotion.h>

namespace Coop
{
[[nodiscard]] bool PlacedBody(SubjectId aObject);
[[nodiscard]] bool ValidBody(const BodySample& aSample);
[[nodiscard]] bool ValidSetting(const BodySetting& aSetting);
// The rotation a share t of the way from a to b, the short way round.
[[nodiscard]] BodyRotation Blend(BodyRotation a, BodyRotation b, float t);
} // namespace Coop
