#pragma once

#include <optional>
#include <string>

// State a plugin hands to the next one across a cog swap. The harness's hot reload sets the pair at start-up
// (TestHarness::Configure, before any hook is installed); a player build has none and hands on nothing.
namespace Hooks
{
using THandOff = void (*)(const char* acpKey, const std::string& acData);
using TTakeHandoff = std::optional<std::string> (*)(const char* acpKey);
using TReleaseHookSpace = bool (*)();
void SetHandoff(THandOff apHandOff, TTakeHandoff apTakeHandoff, TReleaseHookSpace apReleaseSpace) noexcept;
[[nodiscard]] bool ReleaseHookSpace() noexcept;

void HandOff(const char* acpKey, const std::string& acData);
// What the previous plugin handed off under acpKey; nothing when not swapped in.
std::optional<std::string> TakeHandoff(const char* acpKey);
} // namespace Hooks
