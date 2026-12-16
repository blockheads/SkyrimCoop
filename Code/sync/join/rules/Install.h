#pragma once
#include <core/PlacementTypes.h>
#include <join/SaveTypes.h>
#include <join/rules/Talents.h>

namespace Coop
{
enum class InstallPhase : uint8_t
{
    Begin,
    Learning,
    Dress,
    Inventory,
    Personal,
    Placement,
    Finished,
    Failed
};

// Each list is ordered. A failure ends that list immediately with the associated reason.
template <class T> struct RequiredStep
{
    T operation;
    std::string_view failure;
};
enum class CharacterReadStep : uint8_t
{
    Discoveries,
    Personal,
    Carry,
    Talents,
    Validate
};
enum class TalentWrite : uint8_t
{
    Validate,
    Base,
    Skills,
    Shouts,
    ReadLearned,
    Learned,
    Discoveries,
    WriteDiscoveries
};
enum class PersonalWrite : uint8_t
{
    Selections,
    Favorites,
    Globals,
    Effects,
    Condition,
    Finish
};
[[nodiscard]] std::span<const RequiredStep<CharacterReadStep>> CharacterReads();
[[nodiscard]] std::span<const RequiredStep<TalentWrite>> TalentWrites();
[[nodiscard]] std::span<const RequiredStep<PersonalWrite>> PersonalWrites();

struct InstallDecision
{
    InstallPhase phase{};
    std::string_view problem;
    std::optional<TalentObservation> timeout;
};
[[nodiscard]] InstallDecision StartInstallation(InstallPhase aPhase, bool aSheet, bool aExpired);
[[nodiscard]] InstallDecision CheckLearning(std::optional<TalentObservation> aSeen, bool aExpired);
[[nodiscard]] InstallDecision InstallTimeout(InstallPhase aPhase);
[[nodiscard]] InstallPhase AfterInventory(InstallPhase aPhase, bool aSheet, bool aPosition);
enum class OutfitStep : uint8_t
{
    Wait,
    Read,
    Issued,
    Fail
};
struct OutfitResult
{
    OutfitStep step{};
    std::string_view problem;
};
[[nodiscard]] OutfitResult CheckEquipment(EquipmentAccess aAccess, InstallPhase aPhase, bool aSheet, bool aWrite);
enum class GuestPlacementStep : uint8_t
{
    Request,
    Wait,
    Observe,
    Finish
};
[[nodiscard]] GuestPlacementStep PlaceGuest(bool aPort, bool aPosition, bool aAlive, uint64_t aStart, uint64_t aNow,
                                            bool aMoving);
[[nodiscard]] GuestPlacementStep PlacementIssued(PlacementResult aResult);
[[nodiscard]] bool PlacementConfirmed(const std::optional<Location>& aSeen, const Location& aTarget);
} // namespace Coop
