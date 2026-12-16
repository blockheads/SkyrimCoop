#pragma once
#include <copy/CopyTypes.h>
#include <death/DeathTypes.h>
#include <map>
#include <span>
#include <vector>

// A guest's summons follow its body on the host. These keep the body until the guest's next life arrives.
namespace Coop
{
[[nodiscard]] CasterRecovery RecoverCaster(bool aCommands, bool aDead, std::optional<bool> aStillDead = {});
// The departing guest's body, whose servants end with it.
[[nodiscard]] std::optional<ActorKey> DepartingCaster(const CopyView& aView, PlayerId aGone);
[[nodiscard]] std::optional<ActorKey> RetainCaster(const CopyView& aView, PlayerId aPlayer, ActorLife aNext,
                                                   const Representation* apRow, bool aCommands);
enum class CasterStep : uint8_t
{
    Keep,
    Return,
    Drop
};
[[nodiscard]] CasterStep FollowCaster(PlayerId aPlayer, const ActorKey& aCaster, const Representation* apRow);
// Every other body whose servants the leaving host must end. A guest ends only its own.
[[nodiscard]] std::vector<ActorKey> AbandonedCasters(const CopyView& aView, std::span<const ActorKey> aDeparted,
                                                     const std::map<PlayerId, ActorKey>& aRetained);
} // namespace Coop
