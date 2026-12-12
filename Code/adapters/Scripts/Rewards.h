#pragma once
#include <party/RewardPort.h>

namespace Coop::Native
{
// The caller supplies the personal VM context and owns the result until the callback returns.
[[nodiscard]] bool QueueReward(const StoryReward& aReward, bool aQuiet, std::shared_ptr<std::atomic_bool> aDone);
} // namespace Coop::Native
