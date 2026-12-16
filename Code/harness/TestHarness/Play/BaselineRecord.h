#pragma once

#include <Values/CharacterSheet.h>
#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>

namespace TestHarness::Baseline
{
[[nodiscard]] std::string Form(uint32_t aId);
[[nodiscard]] nlohmann::json Personal(const Coop::PersonalState& aState);
[[nodiscard]] nlohmann::json Record(const Coop::CharacterSheet& aSheet, const Coop::Bag& aBag);
} // namespace TestHarness::Baseline
