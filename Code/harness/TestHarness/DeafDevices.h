#pragma once

// A test game deaf to the desktop's keyboard and mouse (SKYRIMCOOP_IGNORE_DEVICES=1, set by the Windows harness: its
// games share the user's desktop). The harness's own input goes through the engine's dispatch, not DirectInput.
namespace TestHarness::DeafDevices
{
// Empties dinput8's device reads when the variable says so: at the harness's first poll.
void Install() noexcept;
} // namespace TestHarness::DeafDevices
