#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace ConsoleHook
{
// Queues a guest console command for execution on the host with an explicit target reference.
void QueueHostCommand(const std::string& aLine, uint32_t aTargetFormId) noexcept;

// True while executing a locally typed console command that may route its operation to the host.
[[nodiscard]] bool InGuestConsole() noexcept;

// Full single-command text of the active console Script during Script::Invoke.
[[nodiscard]] std::string_view CurrentLine() noexcept;
} // namespace ConsoleHook
