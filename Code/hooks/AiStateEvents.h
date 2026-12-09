#pragma once

#include <cstdint>
#include <vector>

// The engine's package, combat, death and scene events (TESPackageEvent, TESCombatEvent, TESDeathEvent,
// TESSceneEvent), combat target switches, headtrack slot changes and the player's in-combat flag raised as
// AiStateChangeEvent; copies get their owner's headtrack slots. On while
// anyone started them (HostEngine, GuestEngine).
namespace AiStateEvents
{
void Start() noexcept;
void Stop() noexcept;
// Whether anyone started them (a copy's headtrack slots are put in only then).
[[nodiscard]] bool Started() noexcept;
// The members of the groups targeting the player, as its last in-combat update (41238 -> 41261) saw them.
[[nodiscard]] std::vector<uint32_t> PlayerFoes() noexcept;
} // namespace AiStateEvents
