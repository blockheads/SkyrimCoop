#pragma once
#include <mounts/MountTypes.h>
#include <span>

namespace Coop
{
enum class RidePrompt : uint8_t
{
    Hide,
    Show,
    ReadNative,
    OfferPassenger
};
struct LinkSeen
{
    Interaction link;
    uint64_t soloPress{};
    std::optional<RidePress> approach;
    std::optional<Interaction> installing;
    ActorLife player;
};
struct LinkClaim
{
    Interaction link;
    bool solo{};
    bool endsApproach{};
};
struct HorseReading
{
    bool dead{};
    bool occupied{};
    bool tracked{};
    std::optional<ActorLife> rider; // Only a registered rider whose own interaction is this slot.
};
enum class HorseSighting : uint8_t
{
    Skip,
    Report,
    Solo
};
struct SaddleReading
{
    bool local{};
    bool quickStarted{};
    bool gettingOnOff{};
    int sitState{};
};
enum class SaddleExit : uint8_t
{
    None,
    EndRide,
    FinishDismount
};
struct SeatedRider
{
    Interaction link;
    bool passenger{};
};

// Native callbacks. Each answer uses only what the callback saw.
[[nodiscard]] RidePrompt DecideRidePrompt(std::optional<bool> aPlayer, std::optional<bool> aNative = {});
[[nodiscard]] bool CanOfferSeat(bool aDeadHorse, bool aRiding);
[[nodiscard]] bool AsksForRide(const std::optional<RidePress>& aApproach, ActorLife aHorse, ActorLife aRider,
                               ActorLife aPlayer);
[[nodiscard]] bool WatchesLink(bool aInstalling, ActorLife aRider, ActorLife aPlayer);
[[nodiscard]] std::optional<LinkClaim> ClaimLink(const LinkSeen& aSeen);
[[nodiscard]] HorseSighting DecideHorseSighting(const HorseReading& aSeen, ActorLife aPlayer);
[[nodiscard]] SaddleExit DecideSaddleExit(const SaddleReading& aSeen);
// The passengers leave first, while the driver still holds the mount.
[[nodiscard]] std::vector<Interaction> DismountOrder(std::span<const SeatedRider> aRiders);
} // namespace Coop
