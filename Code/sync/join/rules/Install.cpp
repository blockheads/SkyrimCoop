#include <array>
#include <join/rules/Install.h>
#include <join/rules/Restore.h>

namespace Coop
{
std::span<const RequiredStep<CharacterReadStep>> CharacterReads()
{
    using enum CharacterReadStep;
    static constexpr auto steps = std::to_array<RequiredStep<CharacterReadStep>>(
        {{Discoveries, "Skyrim is still loading the character's discoveries."},
         {Personal, "Skyrim could not read the character's personal settings and effects."},
         {Carry, "The character's personal effects could not be saved."},
         {Talents, "Skyrim could not read the character's appearance or skills."},
         {Validate, "Skyrim returned an incomplete character. Wait for loading to finish and retry."}});
    return steps;
}

std::span<const RequiredStep<TalentWrite>> TalentWrites()
{
    using enum TalentWrite;
    static constexpr auto steps = std::to_array<RequiredStep<TalentWrite>>(
        {{Validate, "The selected character is incomplete."},
         {Base, "Skyrim could not restore appearance or race."},
         {Skills, "Skyrim could not restore skills."},
         {Shouts, "Skyrim could not restore the party's shouts."},
         {ReadLearned, "Skyrim could not read the new spell and perk lists."},
         {Learned, "Skyrim could not restore words, perks or spells."},
         {Discoveries, "Skyrim could not restore books or crafting discoveries."},
         {WriteDiscoveries, "Skyrim could not restore books or crafting discoveries."}});
    return steps;
}

std::span<const RequiredStep<PersonalWrite>> PersonalWrites()
{
    using enum PersonalWrite;
    static constexpr auto steps = std::to_array<RequiredStep<PersonalWrite>>(
        {{Selections, "Skyrim could not equip the selected magic."},
         {Favorites, "Skyrim could not restore favorite items."},
         {Globals, "Skyrim could not restore personal controls or statistics."},
         {Effects, "Skyrim could not restore active effects."},
         {Condition, "Skyrim could not read health after restoring active effects."},
         {Finish, "Skyrim could not restore the character's condition."}});
    return steps;
}

InstallDecision StartInstallation(InstallPhase aPhase, bool aSheet, bool aExpired)
{
    if (aPhase != InstallPhase::Begin)
        return {aPhase};
    if (aExpired)
        return InstallTimeout(aPhase);
    return {aSheet ? InstallPhase::Learning : InstallPhase::Dress};
}

InstallDecision CheckLearning(std::optional<TalentObservation> aSeen, bool aExpired)
{
    if (!aSeen)
        return {InstallPhase::Failed, "Skyrim could not verify the selected perks and spells."};
    if (aSeen->status == TalentStatus::Ready)
        return {InstallPhase::Dress};
    if (aSeen->status == TalentStatus::Waiting && !aExpired)
        return {InstallPhase::Learning};
    return {InstallPhase::Failed, {}, aSeen};
}

InstallDecision InstallTimeout(InstallPhase aPhase)
{
    using enum InstallPhase;
    if (aPhase == Placement)
        return {Finished};
    if (aPhase == Inventory)
        return {Failed, "Timed out restoring inventory counts."};
    if (aPhase == Personal)
        return {Failed, "Timed out reading the restored inventory."};
    return {Failed, "Timed out restoring equipment."};
}

InstallPhase AfterInventory(InstallPhase aPhase, bool aSheet, bool aPosition)
{
    if (aPhase != InstallPhase::Inventory)
        return aPhase;
    if (aSheet)
        return InstallPhase::Personal;
    return aPosition ? InstallPhase::Placement : InstallPhase::Finished;
}

OutfitResult CheckEquipment(EquipmentAccess aAccess, InstallPhase aPhase, bool aSheet, bool aWrite)
{
    using enum EquipmentAccess;
    if (aAccess == Busy)
        return {OutfitStep::Wait};
    if (aWrite)
    {
        if (aAccess == Issued)
            return {OutfitStep::Issued};
        return {OutfitStep::Fail, "Skyrim could not equip the selected outfit."};
    }
    if (aPhase == InstallPhase::Personal && (!aSheet || aAccess != Observed))
        return {OutfitStep::Fail, "Skyrim could not read the restored inventory."};
    if (aAccess != Observed)
        return {OutfitStep::Fail, "Skyrim could not read the equipped items."};
    return {OutfitStep::Read};
}

GuestPlacementStep PlaceGuest(bool aPort, bool aPosition, bool aAlive, uint64_t aStart, uint64_t aNow, bool aMoving)
{
    if (!aPort || !aPosition || !aAlive || (aNow >= aStart && aNow - aStart >= 2000))
        return GuestPlacementStep::Finish;
    return aMoving ? GuestPlacementStep::Observe : GuestPlacementStep::Request;
}

GuestPlacementStep PlacementIssued(PlacementResult aResult)
{
    if (aResult == PlacementResult::Busy)
        return GuestPlacementStep::Wait;
    // Keep the host's loaded spot if the original cell is no longer safe to enter.
    return aResult == PlacementResult::Unavailable ? GuestPlacementStep::Finish : GuestPlacementStep::Observe;
}

bool PlacementConfirmed(const std::optional<Location>& aSeen, const Location& aTarget)
{
    return aSeen && AtSavedPosition(*aSeen, aTarget);
}
} // namespace Coop
