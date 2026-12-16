#pragma once
#include <holders/HolderTypes.h>

namespace Coop
{
[[nodiscard]] inline LootWorld LootOnLoad(LootWorld aPrevious)
{
    return aPrevious == LootWorld::Joining ? LootWorld::Guest : aPrevious;
}
[[nodiscard]] inline bool RequestHolderList(LootWorld aWorld, uint32_t aHandle, bool aBarter)
{
    return aWorld == LootWorld::Guest && aHandle && !aBarter;
}
[[nodiscard]] inline bool CanTransferStack(LootWorld aWorld, bool aControl, uint32_t aHandle, uint32_t aList,
                                           bool aReady)
{
    return aControl && aHandle && (aWorld != LootWorld::Guest || (aList == aHandle && aReady));
}
enum class TuitionStep : uint8_t
{
    Ignore,
    RereadGold,
    Pay
};
[[nodiscard]] inline TuitionStep PlanTuition(bool aPlaying, int32_t aPaid, const HolderTarget* apTrainer)
{
    if (!aPlaying || aPaid <= 0)
        return TuitionStep::Ignore;
    return apTrainer && apTrainer->id.life != LifeId{} ? TuitionStep::Pay : TuitionStep::RereadGold;
}
} // namespace Coop
