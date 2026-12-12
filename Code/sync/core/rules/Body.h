#pragma once
#include <Values/BodyMotion.h>

namespace Coop
{
[[nodiscard]] bool PlacedBody(SubjectId aObject);
[[nodiscard]] bool ValidBody(const BodySample& aSample);
[[nodiscard]] bool ValidSetting(const BodySetting& aSetting);
} // namespace Coop
