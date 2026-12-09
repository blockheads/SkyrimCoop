#pragma once

struct NiPoint3;
struct PlayerCharacter;
struct TESForm;

// Our calls on the player's travel (future hooks/travel), beside the hooks they pass (PlayerCharacter.cpp).
namespace TravelCalls
{
// Skyrim's own waypoint, past our hooks: not sent (PlaceWaypoint 40535, ClearWaypoint 40536). apWorldOrCell is the
// worldspace or interior cell it is in, never null.
void SetWaypoint(PlayerCharacter& aPlayer, NiPoint3* apPosition, TESForm* apWorldOrCell) noexcept;
void RemoveWaypoint(PlayerCharacter& aPlayer) noexcept;
// The engine repositioned the player (coc) since the last call: its PositionPlayerEvent.
// Experimental: only coc is validated; doors and fast travel may need a more generic hook.
bool ConsumeTeleported() noexcept;
// Unregisters from the engine's event (before the DLL goes: a hot reload).
void StopTeleportEvents() noexcept;
} // namespace TravelCalls
