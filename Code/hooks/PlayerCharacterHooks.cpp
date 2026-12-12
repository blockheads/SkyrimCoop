#include <PlayerCharacter.h>
#include <CriticalStage.h>

#include <ActorExtension.h>

#include <Events.h>
#include <core/PlayerProgressEvent.h>
#include <travel/SetWaypointEvent.h>
#include <travel/RemoveWaypointEvent.h>
#include <core/DifficultyChangeEvent.h>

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


#include <bit>
#include <utility>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/Actor.h>
#include <Functions/Magic.h>
#include <DeathCalls.h>
#include <ItemCalls.h>
#include <TravelCalls.h>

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
    ExtensionOf(aPlayer)->LatestAnimation.Write({});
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

Hooks::Initializer s_playerCharacterHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<AddSkillExperience>();
        Hooks::Install<PlaceWaypoint>();
        Hooks::Install<ClearWaypoint>();
        Hooks::Install<SetGameDifficulty>();
    });
} // namespace

void TravelCalls::SetWaypoint(PlayerCharacter& aPlayer, NiPoint3* apPosition, TESForm* apWorldOrCell) noexcept
{
    return ::PlaceWaypoint::Plain(&aPlayer, apPosition, apWorldOrCell);
}

void TravelCalls::RemoveWaypoint(PlayerCharacter& aPlayer) noexcept
{
    return ::ClearWaypoint::Plain(&aPlayer);
}
