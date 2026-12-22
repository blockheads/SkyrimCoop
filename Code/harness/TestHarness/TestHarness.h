#pragma once

#include <cstdint>
#include <filesystem>

// The plugin configures the harness at load and selects its frame driver at compile time.
// Shared native hooks can also publish observations through harness-owned callback slots.
namespace TestHarness
{
void Configure(const std::filesystem::path& acPluginDirectory);
// Every frame from boot, on the game's main loop, before the client's update.
void Poll();
// Keep serving commands until preparation returns null. Shutdown follows in that same frame.
[[nodiscard]] const char* PrepareUnload();
void Shutdown();
} // namespace TestHarness
