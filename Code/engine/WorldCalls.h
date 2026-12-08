#pragma once

#include <cstdint>

struct Actor;
struct BGSSaveFormBuffer;
struct ModManager;
struct NiPoint3;
struct TESBoundObject;
struct TESObjectCELL;
struct TESObjectREFR;
struct TESWorldSpace;

// Our calls on the world's references (future hooks/world). Each lives beside the hook it passes.
namespace WorldCalls
{
// Skyrim's own turns, past our hooks: not sent (ReferenceHooks/World.cpp, RotateX/Y/Z 19787-19789).
void SetRotation(TESObjectREFR& aReference, float aX, float aY, float aZ) noexcept;
// Skyrim's own lock change record, past our hook (19512).
void LockChange(TESObjectREFR& aReference) noexcept;
// Skyrim's own activation, past our hook (19796), with ScopedActivateOverride raised.
bool Activate(TESObjectREFR& aReference, TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* aObjectToGet, int32_t aCount,
              char aDefaultProcessing) noexcept;

// Skyrim's own spawn, past our hook: not reported as created (ModManager.cpp, 13723). Returns the reference's handle.
uint32_t CreateReference(ModManager& aManager, TESBoundObject* apBase, const NiPoint3& acPosition, const NiPoint3& acRotation,
                         TESObjectCELL* apCell, TESWorldSpace* apWorldSpace) noexcept;
// The same, as PlaceAtMe places a base that is no leveled list (22511): through our hook, so the watcher hears of it.
uint32_t Place(ModManager& aManager, TESBoundObject* apBase, const NiPoint3& acPosition, const NiPoint3& acRotation, TESObjectCELL* apCell,
               TESWorldSpace* apWorldSpace) noexcept;
// Told the form id of each reference the game creates (13723: PlaceAtMe, drops, quests', ash piles), on the
// engine's threads; none while a save loads. One watcher; null stops.
void WatchCreated(void (*apWatcher)(uint32_t aFormId)) noexcept;
// On this thread an explosion places its own object (Explosion::Initialize 43830): each game's explosion does.
[[nodiscard]] bool ExplosionPlaces() noexcept;
// An actor we made, placed past our hook (13723).
uint32_t Spawn(ModManager& aManager, NiPoint3& aPosition, NiPoint3& aRotation, TESObjectCELL* apParentCell, TESWorldSpace* apWorldSpace,
               Actor* apCharacter) noexcept;
// Its base swapped (SetObjectReference, virtual 0x84) and recorded as the engine's pick records it (0x80), unless
// temporary (BaseChange.h); a loaded, enabled reference's 3D loaded again for it.
void SetBaseObject(TESObjectREFR& aReference, TESBoundObject* apBase) noexcept;
// Locks (at that level) or unlocks it and records the change, without raising LockChangeEvent.
bool SetLockState(TESObjectREFR& aReference, bool aLocked, uint8_t aLockLevel) noexcept;
// A form id as a network id (mod and base), in place of the save's own index.
void WriteId(BGSSaveFormBuffer& aBuffer, uint32_t aId) noexcept;
} // namespace WorldCalls
