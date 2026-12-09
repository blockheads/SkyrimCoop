// Actor's item hooks: adding, picking up, dropping, equipping, resets.
#include <Interface/ItemMenuWatch.h>
#include <ItemCalls.h>
#include <References.h>
#include <NetImmerse/NiAVObject.h>
#include <Havok/bhkCollision.h>
#include <Havok/Ragdoll.h>

#include <Papyrus/GuestScripts.h>
#include <items/WornResetEvent.h>
#include <items/LooseItemEvents.h>
#include <items/Overrides.h>

#include <core/World.h>
#include <core/ItemIds.h>
#include <death/DeathDrops.h>
#include <ExtraData/ExtraDataList.h>
#include <items/ScriptEquips.h>
#include <HookSwitch.h>

#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <ScopedSet.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Graphics.h>
#include <Functions/References.h>
#include <PlayerCharacter.h>
#include <ActorExtension.h>
namespace
{
// The count 54661's own test (16133) sees, read without creating the changes (16039): with none it adds nothing.
std::optional<int64_t> HeldCount(const Actor& acActor, const TESForm& acItem) noexcept
{
    if (!acActor.FindContainerChanges())
        return std::nullopt;
    return acActor.GetItemCountInInventory(const_cast<TESForm*>(&acItem));
}

// Papyrus Actor.EquipItem (54661): an item the actor lacks is added past AddInventoryItem (16053), reported here.
struct ScriptEquipItem : Hooks::Detour<54661>
{
    static void Hook(void* apVm, uint32_t aStackId, Actor* apThis, TESForm* apItem, bool aPreventRemoval, bool aSilent)
    {
        const auto cBefore = apThis && apItem ? HeldCount(*apThis, *apItem) : std::nullopt;
        Real(apVm, aStackId, apThis, apItem, aPreventRemoval, aSilent);
        if (!cBefore || *cBefore > 0 || ScopedInventoryOverride::IsOverriden())
            return;
        const int64_t cAfter = HeldCount(*apThis, *apItem).value_or(0);
        if (auto event = ScriptEquips::Arrival(apThis->formID, ItemId(apItem->formID).value_or(GameId{}), static_cast<int32_t>(*cBefore),
                                               static_cast<int32_t>(cAfter), GuestScripts::StoryCalling()))
            World::Post(std::move(*event));
    }
};

// An actor got an item: its inventory change, for its copies.
void ReportAdd(const Actor& acActor, const TESBoundObject& acItem, ExtraDataList* apExtraData, int32_t aCount, const TESObjectREFR* apFrom) noexcept
{
    if (ScopedInventoryOverride::IsOverriden())
        return;
    Inventory::Entry item{};
    item.BaseId = ItemId(acItem.formID).value_or(GameId{});
    item.Count = aCount;
    if (apExtraData)
        ItemCalls::GetItemFromExtraData(item, apExtraData);
    InventoryChangeEvent event(acActor.formID, std::move(item));
    event.StoryGiven = GuestScripts::StoryGiving() && !(apExtraData && ItemCalls::HeldOnlyByDropQuest(*apExtraData));
    event.AliasHeld = apExtraData && ItemCalls::HeldForParty(*apExtraData);
    event.MovedWith = apFrom ? apFrom->formID : 0;
    World::Post(std::move(event));
}

// Set while 37525 runs: 19688 under it does not report its add again.
thread_local bool t_addReported = false;

// Actor::AddObjectToContainer (37525): an item into an actor's inventory, reported before it lands.
struct AddInventoryItem : Hooks::Detour<37525>
{
    static void Hook(Actor* apThis, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner)
    {
        ReportAdd(*apThis, *apItem, apExtraData, aCount, apOldOwner);
        const ScopedSet cScope(t_addReported, true);
        Real(apThis, apItem, apExtraData, aCount, apOldOwner);
    }
};

// TESObjectREFR::sub_19688: an item straight into a reference's inventory changes (the alchemy menu's potion, 51354);
// Actor::AddObjectToContainer (37525) calls it too, having reported its add already.
struct AddToInventory : Hooks::Detour<19688>
{
    static void Hook(TESObjectREFR* apThis, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apFrom)
    {
        if (const auto* cpActor = Cast<Actor>(apThis); cpActor && apItem && !t_addReported)
            ReportAdd(*cpActor, *apItem, apExtraData, aCount, apFrom);
        Real(apThis, apItem, apExtraData, aCount, apFrom);
    }
};

// Actor::PickUpObject (37521): a loose item into an actor's inventory.
struct PickUpObject : Hooks::Detour<37521>
{
    static void* Hook(Actor* apThis, TESObjectREFR* apObject, int32_t aCount, bool aUnk1, float aUnk2)
    {
        if (!ScopedInventoryOverride::IsOverriden())
        {
            Inventory::Entry item{};
            item.BaseId = ItemId(apObject->baseForm->formID).value_or(GameId{});
            item.Count = aCount;

            if (apObject->GetExtraDataList())
                ItemCalls::GetItemFromExtraData(item, apObject->GetExtraDataList());

            // The change always goes to the host; only a temporary object's, outside an activation, goes on to the actor's
            // owner (HostItems): a persistent object's pickup reaches the other games as its activation.
            const bool cUpdateOwner = apObject->IsTemporary() && !ScopedActivateOverride::IsOverriden();

            World::Post(InventoryChangeEvent(apThis->formID, std::move(item), false, cUpdateOwner));
        }

        return Real(apThis, apObject, aCount, aUnk1, aUnk2);
    }
};

// PlayerCharacter::DropObject (40454): an item out of an actor's inventory into the world; Actor::DropObject calls it.
struct DropObject : Hooks::Detour<40454>
{
    static uint32_t* Hook(Actor* apThis, uint32_t* apResult, TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, const NiPoint3* apLocation, const NiPoint3* apRotation)
    {
        Inventory::Entry item{};
        item.BaseId = ItemId(apObject->formID).value_or(GameId{});
        item.Count = -aCount;

        if (apExtraData)
            ItemCalls::GetItemFromExtraData(item, apExtraData);

        World::Post(InventoryChangeEvent(apThis->formID, std::move(item), true));

        const ScopedInventoryOverride _;

        uint32_t* pResult = Real(apThis, apResult, apObject, apExtraData, aCount, apLocation, apRotation);
        // The loose item it made (none when it went into a container instead), by its handle.
        if (const TESObjectREFR* pDropped = apResult ? TESObjectREFR::GetByHandle(*apResult) : nullptr)
            World::Post(ItemDroppedEvent{pDropped->formID});
        return pResult;
    }

    // Skyrim's own drop, past this hook: no report (Actor::DropObject).
    static uint32_t* Plain(Actor* apThis, uint32_t* apResult, TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, const NiPoint3* apLocation, const NiPoint3* apRotation)
    {
        return Real(apThis, apResult, apObject, apExtraData, aCount, apLocation, apRotation);
    }
};

// Actor::ResetInventory (37322): back to its base's template, outfit taken off and put on again, as enabling
// it does (TESObjectREFR::Enable 19800). A copy's is never reset (Copy/Items.cpp).
struct ResetInventory : Hooks::OnOwned<37322>
{
    static void Hook(OwnedRef aOwned, bool aLeveledOnly)
    {
        const ItemMenuWatch::Change cChange(aOwned.Get()); // frees the lists an open item menu lists
        Real(aOwned.Get(), aLeveledOnly);
    }
};

// TESNPC::ResetWornToOutfit (418622): worn items off (16100), the hands emptied, the base's outfit on; past our equip hooks.
// Callers: ResetInventory, InitLoadGame, SetLevel, TESNPC::InitWornOn3D 24725 (inventory-changes.md).
// Four byte arguments (24725's call: r8b, r9b, two stack bytes); the fourth picks the best weapons carried.
struct ResetWornToOutfit : Hooks::Detour<418622>
{
    static void Hook(TESNPC* apNpc, Actor* apActor, bool aUnused3, bool aEquipBestWeapons, bool aUnused5, bool aKeepTlsFlag)
    {
        {
            const ItemMenuWatch::Change cChange(apActor); // its unequips merge worn lists (16067)
            Real(apNpc, apActor, aUnused3, aEquipBestWeapons, aUnused5, aKeepTlsFlag);
        }
        if (apActor)
            World::Post(WornResetEvent{apActor->formID});
    }
};

// KillImpl's (37896) only call: the shield, torch and drawn weapons fall. A player's stay in its hands.
struct DropHeldItemsOnDeath : Hooks::Detour<37320>
{
    static void Hook(Actor* apThis)
    {
        if (DeathDrops::Kept(ExtensionOf(*apThis)->IsPlayer(), World::Get().GetTransport().IsOnline()))
            return;

        Real(apThis);
    }
};

// NiAVObject::GetTotalMass (26020, our name): a 3D's bodies' mass, recursively. A dead player's corpse weighs its body
// alone, not the weapon its hands kept (DeathDrops::HeldIsBody).
struct GetTotalMass : Hooks::Detour<26020>
{
    static float Hook(const NiAVObject* apNode)
    {
        auto* pActor = apNode ? Cast<Actor>(apNode->userData) : nullptr;
        if (!pActor || pActor->GetNiNode() != apNode ||
            DeathDrops::HeldIsBody(DeathDrops::Kept(ExtensionOf(*pActor)->IsPlayer(), World::Get().GetTransport().IsOnline()), pActor->IsDead()))
            return Real(apNode);
        float mass = 0.f;
        for (const bhkWorldObject* pBody : RagdollBodiesOf(*pActor))
            mass += pBody ? BodyMass(*pBody) : 0.f;
        return mass;
    }
};

// Actor::KillImpl (37896): after its 3D went to layer 32 (77998), a dead player's kept weapon leaves collision
// (kNonCollidable); ClearDeathState (37613) puts the 3D back on layer 8 (DeathDrops::HeldIsBody).
struct KillImpl : Hooks::Detour<37896>
{
    static void Hook(Actor* apThis, Actor* apAttacker, float aDamage, bool aSendEvent, bool aRagdollInstant)
    {
        Real(apThis, apAttacker, aDamage, aSendEvent, aRagdollInstant);
        if (DeathDrops::HeldIsBody(DeathDrops::Kept(ExtensionOf(*apThis)->IsPlayer(), World::Get().GetTransport().IsOnline()), apThis->IsDead()))
            return;
        for (bhkWorldObject* pBody : HeldBodiesOf(*apThis))
            SetBodyLayer(*pBody, kNonCollidableLayer);
    }
};

Hooks::Initializer s_actorItemHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<ResetInventory>();
        Hooks::Install<ScriptEquipItem>();
        Hooks::Install<AddInventoryItem>();
        Hooks::Install<AddToInventory>();
        Hooks::Install<PickUpObject>();
        Hooks::Install<DropObject>();
        Hooks::Install<ResetWornToOutfit>();
        Hooks::Install<DropHeldItemsOnDeath>();
        Hooks::Install<GetTotalMass>();
        Hooks::Install<KillImpl>();
    });
} // namespace

void ItemCalls::DropObject(Actor& aActor, TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, NiPoint3* apLocation,
                           NiPoint3* apRotation) noexcept
{
    spdlog::debug("Dropping object, form id: {:X}, count: {}, actor: {:X}", apObject->formID, aCount, aActor.formID);
    uint32_t handle = 0;
    ::DropObject::Plain(&aActor, &handle, apObject, apExtraData, aCount, apLocation, apRotation);
}
