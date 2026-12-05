#pragma once

#include <Misc/BSScript.h>
#include <scripts/CodeReach.h>

// Whether a native acts on this game's player without naming them: its C++ code, or a callee three calls deep,
// addresses one of this game's per-player objects (docs/re/systems/papyrus-guest-scripts.md, "Natives on the
// player"). Read from the code once per native, on first use.
namespace NativeReach
{
// Whether apFunction is bound by SkyrimSE.exe itself (vtable and +0x50 callback inside the game module).
[[nodiscard]] bool IsEngineNative(BSScript::IFunction* apFunction) noexcept;

[[nodiscard]] bool ReachesThisPlayer(BSScript::IFunction* apFunction) noexcept;

// What a native's own code calls (the controls, the screen, the world, a show, a player's progression; CodeReach.h).
[[nodiscard]] Reach CallOf(BSScript::IFunction* apFunction) noexcept;

// What an engine function's own code calls, read the same way: a console function's handler (docs/re/systems/console.md).
[[nodiscard]] Reach CallOf(uintptr_t aFunction) noexcept;
} // namespace NativeReach
