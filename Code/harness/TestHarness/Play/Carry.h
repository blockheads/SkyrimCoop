#pragma once
#include <Values/Identity.h>
#include <nlohmann/json_fwd.hpp>

namespace TestHarness
{
void InspectCarry(nlohmann::json& aRow, Coop::SubjectId aObject);
} // namespace TestHarness
