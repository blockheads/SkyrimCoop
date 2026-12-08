#include <PlayerCharacter.h>
#include <CriticalStage.h>
#include <BSCore/LockOrder.h>

#include <core/ItemIds.h>
#include <ActorExtension.h>


#include <items/Overrides.h>

#include <Events.h>
#include <items/InventoryChangeEvent.h>
#include <items/LooseItemEvents.h>
#include <core/PlayerProgressEvent.h>
#include <travel/SetWaypointEvent.h>
#include <travel/RemoveWaypointEvent.h>
#include <core/DifficultyChangeEvent.h>
#include <core/PlayerTravelQueuedEvent.h>
#include <Papyrus/GuestScripts.h>

#include <core/World.h>

#include <Forms/ActorValueInfo.h>
#include <TES.h>
#include <Camera/PlayerCamera.h>
#include <Forms/SpellItem.h>
#include <Forms/TESObjectWEAP.h>
#include <AI/AIProcess.h>
#include <DefaultObjectManager.h>
#include <EquipManager.h>
#include <Magic/MagicCaster.h>
#include <References.h>

#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Interface/UI.h>


#include <atomic>
#include <bit>
#include <utility>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <ScopedSet.h>
#include <Functions/Actor.h>
#include <Functions/Magic.h>
#include <DeathCalls.h>
#include <ItemCalls.h>
#include <TravelCalls.h>

PlayerCharacter* PlayerCharacter::Get() noexcept
{
    POINTER_SKYRIMSE(PlayerCharacter*, s_character, 401069);

    return *s_character.Get();
}

const GameArray<TintMask*>& PlayerCharacter::GetTints() const noexcept
{
    if (overlayTints)
        return *overlayTints;

    return baseTints;
}

bool PlayerCharacter::CenterOnCell(const char* acpEditorId, TESObjectCELL* apCell) noexcept
{
    ENGINE_FUNCTION(s_centerOnCell, 40437);
    return s_centerOnCell(this, acpEditorId, apCell);
}

void PlayerCharacter::RebuildTintMasks() noexcept
{
    ENGINE_FUNCTION(s_rebuildTintMasks, 40696);
    s_rebuildTintMasks(this);
}

void PlayerCharacter::SetDifficulty(const int32_t aDifficulty, bool /*aForceUpdate*/, bool /*aExpectGameDataLoaded*/) noexcept
{
    if (aDifficulty > 5 || aDifficulty < 0)
        return;

    int32_t* difficultySetting = Settings::GetDifficulty();
    *difficultySetting = difficulty = aDifficulty;
}

void PlayerCharacter::SetAIDriven(bool aDriven) noexcept
{
    ENGINE_FUNCTION(s_setAiDriven, 40586);
    s_setAiDriven.Get()(this, aDriven);
}

void DeathCalls::Revive(PlayerCharacter& aPlayer) noexcept
{
    // What its hands hold: still marked worn after Resurrect, but no longer in hand.
    TESForm* hands[2]{};
    if (aPlayer.currentProcess)
        std::copy_n(aPlayer.currentProcess->equippedObject, 2, hands);
    // Timed effects stay gone; abilities (base, race, perks, AddSpell) and enchantments come back.
    aPlayer.Resurrect(false);
    aPlayer.CastPermanentMagic(false, true, true, true);
    aPlayer.CastPermanentMagic(true, false, false, false);
    aPlayer.ApplyPerksFromBase();
    if (MagicCaster* pCaster = aPlayer.GetMagicCaster(MagicSystem::INSTANT))
    {
        // MagicCaster's permanent cast (34402), as CastPermanentMagic casts the base's.
        ENGINE_FUNCTION(s_castPermanent, 34402);
        for (uint32_t i = 0; i < aPlayer.addedSpells.size; ++i)
            if (SpellItem* pSpell = aPlayer.addedSpells.Get(i))
                s_castPermanent(pCaster, pSpell, true);
    }
    aPlayer.DoReset3D(true);
    // Its body, hidden in place of an ash pile's end (death-disintegrate.md).
    CriticalStage::ShowPlayerBody();
    // Its graph runs and it speaks again: death stopped both, and only a load sets them for the player.
    aPlayer.flags2 |= aPlayer.ActorFlags::SHOULD_ANIM_GRAPH_UPDATE | aPlayer.ActorFlags::CAN_SPEAK;
    // Back in its hands.
    for (uint32_t hand = 0; hand < 2; ++hand)
    {
        TESForm* pItem = hands[hand];
        // A two-handed weapon is in both: equipped once.
        if (!pItem || (hand == 0 && pItem == hands[1]) || (aPlayer.currentProcess && aPlayer.currentProcess->equippedObject[hand] == pItem))
            continue;
        if (Cast<SpellItem>(pItem))
            ItemCalls::EquipSpell(*EquipManager::Get(), &aPlayer, pItem, hand);
        else
        {
            // Still marked worn: taken off first, or the inventory keeps a stale worn entry.
            const auto& cObjects = DefaultObjectManager::Get();
            TESForm* pSlot = Cast<TESObjectWEAP>(pItem) ? (hand ? cObjects.rightEquipSlot : cObjects.leftEquipSlot) : nullptr;
            ItemCalls::UnEquip(*EquipManager::Get(), &aPlayer, pItem, nullptr, 1, pSlot, false, false, false, false, nullptr);
            ItemCalls::Equip(*EquipManager::Get(), &aPlayer, pItem, nullptr, 1, pSlot, false, false, false, false);
        }
    }
    if (PlayerCamera* pCamera = PlayerCamera::Get())
        pCamera->LeaveBleedout(false);
    // Its death action is over: a copy made now starts standing.
    aPlayer.GetExtension()->LatestAnimation.Write({});
}

void DeathCalls::HoldDeathReload(bool aHold) noexcept
{
    POINTER_SKYRIMSE(Setting, s_reloadTime, 371051);
    static std::optional<uint64_t> s_saved;
    if (aHold == s_saved.has_value())
        return;
    if (aHold)
    {
        s_saved = s_reloadTime->data;
        s_reloadTime->data = std::bit_cast<uint32_t>(1e9f);
    }
    else if (const auto cSaved = std::exchange(s_saved, std::nullopt))
        s_reloadTime->data = *cSaved;
}

namespace
{
std::function<bool(TESObjectREFR&)> s_pickUpGate;
thread_local bool t_pickUpGranted = false;

struct PickUpObject : Hooks::Detour<40533>
{
    static char Hook(PlayerCharacter* apThis, TESObjectREFR* apObject, int32_t aCount, bool aUnk1, bool aUnk2)
    {
        // Taken already (the host granted it to another player this frame): the engine would hand it out again.
        if (apObject && apObject->IsDeleted())
            return false;
        // A guest's reach for the party's loose item: the host's game decides who gets it.
        if (!t_pickUpGranted && s_pickUpGate && apObject && s_pickUpGate(*apObject))
        {
            World::Post(ItemPickUpEvent{apObject->formID});
            return false;
        }

        Inventory::Entry item{};
        item.BaseId = ItemId(apObject->baseForm->formID).value_or(GameId{});
        item.Count = aCount;

        if (apObject->GetExtraDataList() && !ScopedExtraDataOverride::IsOverriden())
        {
            const ScopedExtraDataOverride _;
            ItemCalls::GetItemFromExtraData(item, apObject->GetExtraDataList());
        }

        // Always posted. A placed (not temporary) object is picked up in every game through the activation sync, so only a
        // temporary one's change is passed on (UpdateClients).
        const bool cUpdateClients = apObject->IsTemporary() && !ScopedActivateOverride::IsOverriden();

        InventoryChangeEvent event(apThis->formID, std::move(item), false, cUpdateClients);
        event.AliasHeld = apObject->GetExtraDataList() && ItemCalls::HeldForParty(*apObject->GetExtraDataList());
        World::Post(std::move(event));

        const ScopedInventoryOverride _;

        return Real(apThis, apObject, aCount, aUnk1, aUnk2);
    }
};

// PlayerCharacter::AddSkillExperience (40488, CommonLibSSE-NG): the advance object is r9, action the fifth argument.
struct AddSkillExperience : Hooks::Detour<40488>
{
    static void Hook(PlayerCharacter* apThis, int32_t aSkill, float aExperience, TESForm* apAdvanceObject, uint32_t aAdvanceAction)
    {
        Real(apThis, aSkill, aExperience, apAdvanceObject, aAdvanceAction);
        if (aExperience > 0.f && aSkill >= ActorValueInfo::kOneHanded && aSkill <= ActorValueInfo::kEnchanting)
            World::Post(PlayerProgressEvent{});
    }
};

// The map menu places the player's marker (MapMenu::PlaceMarker 53113, then the terrain pick 53114).
struct PlaceWaypoint : Hooks::Detour<40535>
{
    static void Hook(PlayerCharacter* apThis, NiPoint3* apPosition, TESForm* apWorldOrCell)
    {
        Vector3_NetQuantize position{};
        position.x = apPosition->x;
        position.y = apPosition->y;
        position.z = apPosition->z;

        World::Post(SetWaypointEvent(position, apWorldOrCell ? apWorldOrCell->formID : 0));

        return Real(apThis, apPosition, apWorldOrCell);
    }

    // Skyrim's own marker, past this hook: another player's placed here (PlayerCharacter::SetWaypoint).
    static void Plain(PlayerCharacter* apThis, NiPoint3* apPosition, TESForm* apWorldOrCell)
    {
        Real(apThis, apPosition, apWorldOrCell);
    }
};

// Only the map's "remove marker" is the player's choice; the engine also clears it outside the map.
struct ClearWaypoint : Hooks::Detour<40536>
{
    static void Hook(PlayerCharacter* apThis)
    {
        static const BSFixedString s_mapMenu("MapMenu");
        if (const UI* pUI = UI::Get(); pUI && pUI->GetMenuOpen(s_mapMenu))
            World::Post(RemoveWaypointEvent());

        return Real(apThis);
    }

    // Skyrim's own removal, past this hook: another player's removed here (PlayerCharacter::RemoveWaypoint).
    static void Plain(PlayerCharacter* apThis)
    {
        Real(apThis);
    }
};

// Every difficulty the engine sets, after writing iDifficulty: the settings menu (53310), its defaults (36622), the
// saved settings applied (36598) and a profile's.
struct SetGameDifficulty : Hooks::Detour<40563>
{
    static void Hook(PlayerCharacter* apThis, int32_t aDifficulty)
    {
        Real(apThis, aDifficulty);
        World::Post(DifficultyChangeEvent{static_cast<uint32_t>(*Settings::GetDifficulty())});
    }
};

// The player's PositionPlayerEvent (CommonLibSSE; skymp's "positionPlayer"), sent by 40438 for every
// travel: doors, fast travel, MoveTo, coc (docs/re/systems/player-travel.md).
struct PositionPlayerEvent
{
    enum Type : uint32_t
    {
        kPre = 0,
        kPreUpdatePackages = 1,
        kPostUpdatePackages = 2,
        kPost = 3,
        kFinish = 4
    };
    Type Phase;
};

struct PositionPlayerSink final : BSTEventSink<PositionPlayerEvent>
{
    BSTEventResult OnEvent(const PositionPlayerEvent* apEvent, const EventDispatcher<PositionPlayerEvent>*) override
    {
        spdlog::info("PositionPlayerEvent phase {}", static_cast<uint32_t>(apEvent->Phase));
        if (apEvent->Phase == PositionPlayerEvent::kFinish)
            Teleported = true;
        return BSTEventResult::kOk;
    }

    bool Teleported = false;
};

PositionPlayerSink s_positionPlayerSink;
bool s_positionPlayerRegistered = false;

// PlayerCharacter's BSTEventSource<PositionPlayerEvent> base: +0x388 on 1.6.1170, from the game's
// RTTI (its base class descriptor's mdisp); CommonLibSSE's 0x380 is the SE layout.
EventDispatcher<PositionPlayerEvent>* PositionPlayerSource() noexcept
{
    constexpr size_t cPositionPlayerSource = 0x388 + SkyrimRuntime::PlayerShift;
    auto* pPlayer = PlayerCharacter::Get();
    return pPlayer ? reinterpret_cast<EventDispatcher<PositionPlayerEvent>*>(reinterpret_cast<uint8_t*>(pPlayer) + cPositionPlayerSource)
                   : nullptr;
}

uint64_t s_queuedTravel = 0;
std::atomic<uint64_t> s_announcedTravel = 0;
std::optional<PlayerTargetLocation> s_pendingTravel;

struct ProcessQueuedTravel : Hooks::Detour<40438>
{
    static uintptr_t Hook(PlayerCharacter* apPlayer)
    {
        const auto& cTarget = apPlayer->queuedTarget;
        if (!cTarget.Valid || !World::Get().GetTransport().IsOnline())
        {
            s_pendingTravel.reset();
            return Real(apPlayer);
        }
        // Another game's party call moved this player (a story's MoveTo on each player): its own move, it leads no one.
        if (GuestScripts::TakeMirroredMove())
        {
            s_pendingTravel.reset();
            return Real(apPlayer);
        }
        // coc writes queuedTarget inline, bypassing 40442. Observe it where every move is consumed (40438).
        if (!s_pendingTravel || s_pendingTravel->World != cTarget.World || s_pendingTravel->Interior != cTarget.Interior ||
            s_pendingTravel->Position.x != cTarget.Position.x || s_pendingTravel->Position.y != cTarget.Position.y ||
            s_pendingTravel->Position.z != cTarget.Position.z || s_pendingTravel->Angle.z != cTarget.Angle.z)
        {
            s_pendingTravel = cTarget;
            const uint64_t cQueued = ++s_queuedTravel;
            const auto& cAt = cTarget.Position;
            const PlayerTravelQueuedEvent cEvent{
                cTarget.World ? cTarget.World->formID : 0,
                cTarget.Interior ? cTarget.Interior->formID : 0,
                {cAt.x, cAt.y, cAt.z}, cTarget.Angle.z};
            World::Queue([cEvent, cQueued] {
                World::Get().GetDispatcher().trigger(cEvent);
                s_announcedTravel = cQueued;
            });
        }
        // Send the destination before the native load blocks this game's updates.
        if (s_announcedTravel.load() != s_queuedTravel)
            return 0;
        s_pendingTravel.reset();
        return Real(apPlayer);
    }
};

Hooks::Initializer s_playerCharacterHooks(
    []
    {
        const HookGate cGate(__FILE__);
        // 40438 runs native travel on its original thread; its locks are not introduced by this wrapper.
        LockOrder::IgnoreFrames(Hooks::EntryOf<ProcessQueuedTravel>());
        Hooks::Install<ProcessQueuedTravel>();
        Hooks::Install<PickUpObject>();
        Hooks::Install<AddSkillExperience>();
        Hooks::Install<PlaceWaypoint>();
        Hooks::Install<ClearWaypoint>();
        Hooks::Install<SetGameDifficulty>();
    });
} // namespace

void ItemCalls::SetPickUpGate(std::function<bool(TESObjectREFR&)> aGate) noexcept
{
    s_pickUpGate = std::move(aGate);
}

void ItemCalls::PickUpGranted(PlayerCharacter& aPlayer, TESObjectREFR& aObject, int32_t aCount) noexcept
{
    const ScopedSet cScope(t_pickUpGranted, true);
    ::PickUpObject::Hook(&aPlayer, &aObject, aCount, false, true);
}

void TravelCalls::SetWaypoint(PlayerCharacter& aPlayer, NiPoint3* apPosition, TESForm* apWorldOrCell) noexcept
{
    return ::PlaceWaypoint::Plain(&aPlayer, apPosition, apWorldOrCell);
}

void TravelCalls::RemoveWaypoint(PlayerCharacter& aPlayer) noexcept
{
    return ::ClearWaypoint::Plain(&aPlayer);
}

bool TravelCalls::ConsumeTeleported() noexcept
{
    if (!s_positionPlayerRegistered)
    {
        auto* pSource = PositionPlayerSource();
        if (!pSource)
            return false;
        pSource->RegisterSink(&s_positionPlayerSink);
        s_positionPlayerRegistered = true;
    }
    return std::exchange(s_positionPlayerSink.Teleported, false);
}

void TravelCalls::StopTeleportEvents() noexcept
{
    // A hot reload leaves this DLL's code loaded but its state torn down: a sink left registered
    // would be called into it on the next teleport.
    if (!std::exchange(s_positionPlayerRegistered, false))
        return;
    if (auto* pSource = PositionPlayerSource())
        pSource->UnRegisterSink(&s_positionPlayerSink);
}

void PlayerCharacter::StartedRiding(Actor* apMount) noexcept
{
    ENGINE_FUNCTION(s_onMountStarted, 40725);
    if (apMount)
        s_onMountStarted(this, &apMount);
}
