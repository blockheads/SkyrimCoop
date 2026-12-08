#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include <Magic/EffectItem.h>
#include <NoCopyMove.h>
#include <Primitives.h>
#include <Structs/Inventory.h>
#include <Structs/MagicEquipment.h>
#include <Structs/Recipe.h>

struct Actor;
struct AlchemyItem;
struct EnchantmentItem;
struct MagicItem;
struct EquipManager;
struct ExtraDataList;
struct NiPoint3;
struct PlayerCharacter;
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
void GetItemFromExtraData(Inventory::Entry& arEntry, ExtraDataList* apExtraDataList) noexcept;
// A new list with the item's extra data, none without any; aCounted: holding its count too, for an add.
ExtraDataList* GetExtraDataFromItem(const Inventory::Entry& arEntry, bool aCounted = false) noexcept;
// The item's extra data (enchantment, charge, poison, tempering, soul, name) onto a list: a loose item's own.
void SetItemExtraData(ExtraDataList& aList, const Inventory::Entry& acEntry) noexcept;
// The carried stack like acEntry (its extra data, worn or not; ItemChanges::FindStack): its own list, which a
// removal names. None for a plain entry or no such stack.
ExtraDataList* FindCarriedStack(const TESObjectREFR& acReference, TESBoundObject& aObject, const Inventory::Entry& acEntry) noexcept;
Inventory GetInventory(const TESObjectREFR& acReference) noexcept;
Inventory GetInventory(const TESObjectREFR& acReference, const std::function<bool(TESForm&)>& aFilter) noexcept;
void SetInventory(TESObjectREFR& aReference, const Inventory& aInventory) noexcept;
std::vector<uint32_t> RemoveNonQuestItems(TESObjectREFR& aReference, Inventory& aCurrentInventory) noexcept;
void SetInventoryRetainingQuestItems(TESObjectREFR& aReference, Inventory& aCurrentInventory, const Inventory& acSourceInventory) noexcept;
void AddOrRemoveItem(TESObjectREFR& aReference, const Inventory::Entry& arEntry, bool aIsSettingInventory = false) noexcept;
// How many of the item it holds, as the menus count (engine/ContainerCount.h, not 16108); none for no container or item.
std::optional<int32_t> GetContainerCount(const TESObjectREFR& acReference, TESBoundObject* apItem) noexcept;
// Adds or removes the difference to hold that many, past our inventory hooks; false for no container or item.
bool SetContainerCount(TESObjectREFR& aReference, TESBoundObject* apItem, int32_t aCount) noexcept;
// Off: a reference placed with a leveled base (ExtraLeveledItemBase, XLIB) keeps its placeholder when its cell
// loads (the pick, 20232, skipped), its base coming from the host's pick.
void SetPicksLeveledBases(bool aPicks) noexcept;
// Off: a container menu's take or store is proposed to the host (ContainerTransfers) instead of moved here.
void SetMovesContainerItems(bool aMoves) noexcept;
// A guest's (docs/design/dropped-items.md): true for a loose item the host grants, whose pickup the engine then
// leaves (ItemPickUpEvent raised instead); empty for none.
void SetPickUpGate(std::function<bool(TESObjectREFR&)> aGate) noexcept;
// Picks it up as the player does (PickUpObject 40533, our hook's events), past the gate: a granted pickup.
void PickUpGranted(PlayerCharacter& aPlayer, TESObjectREFR& aObject, int32_t aCount) noexcept;
// Every item it holds and how many: its base container's (leveled lists aside: rolled into the changes) and its
// changes'. Rolls nothing.
[[nodiscard]] std::vector<std::pair<TESBoundObject*, int32_t>> GetContainerItems(const TESObjectREFR& acReference) noexcept;
// Off: a world container's leveled entries are not rolled here (InitLeveledItems 16129 skipped for a
// non-actor's changes), its contents coming from the host's roll; an actor's still roll.
void SetRollsWorldContainers(bool aRolls) noexcept;
enum class AliasHolds : uint8_t
{
    None,
    DropQuest,
    Party
};
// Which quest aliases hold this stack (PartyItems::AliasBrings).
[[nodiscard]] AliasHolds AliasHold(const ExtraDataList& acList) noexcept;
// A quest alias holds this stack, not only a player's drop's quest: the party's.
[[nodiscard]] inline bool HeldForParty(const ExtraDataList& acList) noexcept
{
    return AliasHold(acList) == AliasHolds::Party;
}
// Only a drop's quest holds it: still whoever's it was, no gift when a script hands it over.
[[nodiscard]] inline bool HeldOnlyByDropQuest(const ExtraDataList& acList) noexcept
{
    return AliasHold(acList) == AliasHolds::DropQuest;
}
// Its effects as the session names them (a player-made item's, made again from them elsewhere); none when one cannot
// be named (no effect, a created one).
[[nodiscard]] std::optional<std::vector<Inventory::EffectItem>> SessionEffects(const MagicItem& acItem) noexcept;
// A player-made potion or poison's recipe; none for a plugin's form, food, or effects another game cannot make
// (a created effect, a condition).
[[nodiscard]] std::optional<Recipe> PotionRecipeOf(const TESForm* apForm) noexcept;
EnchantmentItem* CreateEnchantment(const Inventory::EnchantmentData& aData) noexcept;
// This game's potion or poison for it, as the alchemy menu makes one (AddPotion 36167, AddPoison 36168): the
// engine's own when it has one with the same effects. Its reference is kept, as any inventory may hold the form.
[[nodiscard]] AlchemyItem* MakePotion(const Recipe& acRecipe) noexcept;
} // namespace ItemCalls

// Effects for a new magic item as BGSCreatedObjectManager's adds take them (they copy them), freed with it.
struct NewEffects
{
    NewEffects() noexcept = default;
    ~NewEffects() noexcept;
    NO_COPY_MOVE(NewEffects);

    // False when an effect is not in this game.
    [[nodiscard]] bool Set(const std::vector<Inventory::EffectItem>& acEffects) noexcept;

    GameArray<EffectItem> Array;
};

