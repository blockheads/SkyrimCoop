#pragma once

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
} // namespace MovementCalls
