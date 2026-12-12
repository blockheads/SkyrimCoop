#pragma once
#include <string>

namespace TestHarness::EngineCalls
{
void EndConsolePauses() noexcept;
void SetUITaskQueue(void (*apAddUITask)(void*)) noexcept;
bool CenterOnCell(const char* acpEditorId) noexcept;
void ExecuteConsoleCommand(const char* acpLine) noexcept;
void RunConsoleCommand(const std::string& acLine) noexcept;
bool IsMenuOpen(const char* apMenu);
} // namespace TestHarness::EngineCalls
