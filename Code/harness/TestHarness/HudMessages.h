#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Keep HUD notifications in display order so a scenario can compare both games.
namespace TestHarness::HudMessages
{
void Shown(const char* apText);
// aShown: how many lines this game has shown in all, a cursor for what came after.
[[nodiscard]] std::vector<std::string> Recent(uint64_t& aShown);
} // namespace TestHarness::HudMessages
