#pragma once

#include <Primitives.h>

#include <cstdint>
#include <string>

struct Actor;
struct TESNPC;

// Our calls making characters (future hooks/characters).
namespace CharacterCalls
{
// Allocated (our allocator hook adds the extension) and built past our constructor hook (Actor.cpp, 40245).
GamePtr<Actor> New() noexcept;
// A guest's own NPC, without AI or 3D until the host spawns its copy (GuestNpcs::Held).
[[nodiscard]] bool IsHeldOnGuest(Actor& aActor) noexcept;
// Load3D (19727), from the loader threads: true refuses it while held; false lets it load.
[[nodiscard]] bool RefuseHeld3D(Actor& aActor) noexcept;
// A load job of its ended (QueuedReference::Finish 13022): NpcHeldEvent if refused, then ApplyHeld3D.
void FinishLoad3D(Actor& aActor) noexcept;
// Its 3D as the held rule says: none while held (reloaded, so refused), queued once not after a refused load.
void ApplyHeld3D(Actor& aActor) noexcept;
// Places a brand new actor in the world
GamePtr<Actor> Create(TESNPC* apBaseForm) noexcept;
// A new NPC base from another game's record of one (FormState), the player's defaults under it.
TESNPC* CreateNpc(const std::string& acBuffer, uint32_t aChangeFlags) noexcept;
void Deserialize(TESNPC& aNpc, const std::string& acBuffer, uint32_t aChangeFlags) noexcept;
void Initialize(TESNPC& aNpc) noexcept;
} // namespace CharacterCalls
