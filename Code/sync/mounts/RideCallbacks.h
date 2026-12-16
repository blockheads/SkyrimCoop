#pragma once
#include <mounts/MountTypes.h>
#include <span>

namespace Coop
{
// Answers for mount callbacks, from what the callback saw. Reservations go through RideInputs.
struct RideCallbacks
{
    [[nodiscard]] static RidePrompt Prompt(std::optional<bool> aPlayer, std::optional<bool> aNative = {});
    [[nodiscard]] static bool OfferSeat(bool aDeadHorse, bool aRiding);
    [[nodiscard]] static bool AskForRide(const std::optional<RidePress>& aApproach, ActorLife aHorse, ActorLife aRider,
                                         ActorLife aPlayer);
    [[nodiscard]] static bool Watch(bool aInstalling, ActorLife aRider, ActorLife aPlayer);
    [[nodiscard]] static std::optional<LinkClaim> Claim(const LinkSeen& aSeen);
    [[nodiscard]] static HorseSighting Sight(const HorseReading& aSeen, ActorLife aPlayer);
    [[nodiscard]] static SaddleExit Leave(const SaddleReading& aSeen);
    [[nodiscard]] static std::vector<Interaction> Dismount(std::span<const SeatedRider> aRiders);
};
} // namespace Coop
