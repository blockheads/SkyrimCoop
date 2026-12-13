#pragma once
#include <Values/WorldCommand.h>
#include <optional>
#include <party/ActivityTypes.h>
#include <string_view>

namespace Coop
{
// No command means Skyrim executes the operation here, including player and private quest commands.
[[nodiscard]] std::optional<WorldCommand> ConsoleEdit(std::string_view aFunction, std::string_view aLine,
                                                     uint32_t aTarget);
[[nodiscard]] bool NativePlacement(bool aHost, const WorldCommand& aEdit);
[[nodiscard]] bool MayEdit(PlayerId aSender, const ActorFacts& aPlayer, const WorldCommand& aCommand);
} // namespace Coop
