#pragma once

// The console (docs/re/systems/console.md).
namespace ConsoleLines
{
// Queues the line as typed (Console::ExecuteCommand 442672). Queued lines run between frames (Intercepts/Frames.cpp).
void Execute(const char* acpLine) noexcept;
} // namespace ConsoleLines
