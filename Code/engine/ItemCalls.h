#pragma once

#include <cstdint>

#include <Structs/Inventory.h>
#include <Structs/MagicEquipment.h>

struct Actor;
struct EquipManager;
struct ExtraDataList;
struct NiPoint3;
struct TESBoundObject;
struct TESForm;
struct TESObjectREFR;

// Our item calls on engine objects (future hooks/items). Each lives beside the hook it depends on.
namespace ItemCalls
{
// The engine's equip calls past a copy's refusal (ScopedEquipOverride, read by Copy/Equipment.cpp, where these live).
void* Equip(EquipManager& aManager, Actor* apActor, TESForm* apItem, ExtraDataList* apExtraDataList, int aCount, TESForm* apSlot,
            bool abQueueEquip, bool abForceEquip, bool abPlaySound, bool abApplyNow);
void* UnEquip(EquipManager& aManager, Actor* apActor, TESForm* apItem, ExtraDataList* apExtraDataList, int aCount, TESForm* apSlot,
              bool abQueueEquip, bool abForceEquip, bool abPlaySound, bool abApplyNow, TESForm* apSlotToReplace);
void* EquipSpell(EquipManager& aManager, Actor* apActor, TESForm* apSpell, uint32_t aSlotId);
void* UnEquipSpell(EquipManager& aManager, Actor* apActor, TESForm* apSpell, uint32_t aSlotId);
void* EquipShout(EquipManager& aManager, Actor* apActor, TESForm* apShout);
void* UnEquipShout(EquipManager& aManager, Actor* apActor, TESForm* apShout);
void UnequipAll(EquipManager& aManager, Actor* apActor);
void RemoveAllItems(TESObjectREFR& aReference) noexcept;

// Skyrim's own drop, past our hook: not sent (ActorHooks/Item.cpp). Runs the player's drop original for any actor.
void DropObject(Actor& aActor, TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, NiPoint3* apLocation,
                NiPoint3* apRotation) noexcept;
Inventory GetActorInventory(const Actor& acActor) noexcept;
MagicEquipment GetMagicEquipment(const Actor& acActor) noexcept;
Inventory GetEquipment(const Actor& acActor) noexcept;
void SetActorInventory(Actor& aActor, const Inventory& acInventory) noexcept;
void SetMagicEquipment(Actor& aActor, const MagicEquipment& acEquipment) noexcept;
void UnEquipAll(Actor& aActor) noexcept;
void SetWeaponDrawnEx(Actor& aActor, bool aDraw) noexcept;
void DropOrPickUpObject(Actor& aActor, const Inventory::Entry& arEntry, NiPoint3* apLocation, NiPoint3* apRotation) noexcept;
void FixVampireLordModel(Actor& aActor) noexcept;
} // namespace ItemCalls
