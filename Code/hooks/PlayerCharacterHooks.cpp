#include <PlayerCharacter.h>

#include <Events.h>
#include <core/PlayerProgressEvent.h>
#include <travel/SetWaypointEvent.h>
#include <travel/RemoveWaypointEvent.h>
#include <core/DifficultyChangeEvent.h>

#include <core/World.h>

#include <Forms/ActorValueInfo.h>
#include <TES.h>
#include <References.h>

#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Interface/UI.h>

#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/Actor.h>
#include <TravelCalls.h>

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
