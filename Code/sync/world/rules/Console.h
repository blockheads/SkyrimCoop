#pragma once
#include <Values/WorldCommand.h>
#include <optional>
#include <party/ActivityTypes.h>
#include <string_view>

namespace Coop
{
inline constexpr uint32_t kScriptMarker = 0x3b;
[[nodiscard]] bool WaitForMarker(uint64_t aStart, uint64_t aNow);
// No command means Skyrim executes the operation here, including player and private quest commands.
[[nodiscard]] std::optional<WorldCommand> ConsoleEdit(std::string_view aFunction, std::string_view aLine,
                                                     uint32_t aTarget);
[[nodiscard]] bool MayEdit(PlayerId aSender, const ActorFacts& aPlayer, const WorldCommand& aCommand);
} // namespace Coop
