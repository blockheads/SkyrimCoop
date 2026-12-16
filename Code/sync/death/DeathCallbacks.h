#pragma once
#include <death/DeathTypes.h>

namespace Coop
{
// Questions the native death adapter asks with facts it has just read.
struct DeathCallbacks
{
    [[nodiscard]] static bool WeighsRagdoll(bool aPlayer, bool aDead);
    [[nodiscard]] static bool HidesMarkedBody(std::optional<bool> aDead);
    [[nodiscard]] static CasterRecovery Caster(bool aCommands, bool aDead, std::optional<bool> aStillDead = {});
    [[nodiscard]] static bool KeepsProcess(bool aCommands);
};
} // namespace Coop
