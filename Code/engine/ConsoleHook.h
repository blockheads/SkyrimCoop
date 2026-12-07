#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace ConsoleHook
{
// Runs a guest's console line on the host now, on that reference (0: none).
void RunHostCommand(const std::string& acLine, uint32_t aTargetFormId) noexcept;

// True while executing a locally typed console command that may route its operation to the host.
[[nodiscard]] bool InGuestConsole() noexcept;

// Full single-command text of the active console Script during Script::Invoke.
[[nodiscard]] std::string_view CurrentLine() noexcept;
} // namespace ConsoleHook
