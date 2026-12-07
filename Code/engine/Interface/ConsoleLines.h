#pragma once

struct TESObjectREFR;

// The console (docs/re/systems/console.md).
namespace ConsoleLines
{
// Queues the line as typed; it runs later in the frame (Console::ExecuteCommand 442672, RunQueuedCommands 442673).
void Execute(const char* acpLine) noexcept;
// Runs the line now on apTarget (null: no reference), as RunQueuedCommands runs each queued one.
void Run(const char* acpLine, TESObjectREFR* apTarget) noexcept;
} // namespace ConsoleLines
