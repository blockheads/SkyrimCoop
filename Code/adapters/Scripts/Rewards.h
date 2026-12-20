#pragma once
#include <Misc/BSScript.h>
#include <party/RewardPort.h>
#include <scripts/ScriptTypes.h>

namespace Coop::Native
{
// A Papyrus relationship rank as the level 24075 stores.
using RankLevel = int32_t (*)(int32_t);
// The caller supplies the personal VM context and owns the result until the callback returns.
[[nodiscard]] bool QueueReward(const StoryReward& aReward, bool aQuiet, RankLevel aLevel,
                               std::shared_ptr<std::atomic_bool> aDone);
[[nodiscard]] bool QueueStat(BSScript::IVirtualMachine& aVm, const BSFixedString& aMethod, const PlayerStat& aCall,
                             std::shared_ptr<StatCompletion> aResult);
} // namespace Coop::Native
