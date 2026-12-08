#pragma once

#include <cstdint>

struct Actor;
struct NiPoint3;
struct TESObjectCELL;
struct TESObjectREFR;

// Our moves of engine objects (future hooks/movement), beside the SetPosition hook they pass (ActorHooks/Movement.cpp).
namespace MovementCalls
{
// MoveTo past a copy's refusal (ScopedReferencesOverride). Skyrim: MoveTo can fail, deleting the object.
void MoveTo(const TESObjectREFR& aReference, TESObjectCELL* apCell, const NiPoint3& acPosition) noexcept;
// Its place set at once (SetPosition, synced to Havok), past a copy's refusal.
void ForcePosition(Actor& aActor, const NiPoint3& acPosition) noexcept;
// Its own 3D's bodies on that layer in the world (its capsule's group) or out of it for 0, keyframed either way
// (BodiesLayer::For's steps, queued as the engine queues them: 36922 to 36929). False: as wanted already, or no 3D.
bool SetBodiesLayer(Actor& aActor, uint8_t aLayer, const Actor* apGroupOf = nullptr) noexcept;
} // namespace MovementCalls
