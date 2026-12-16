#include <scripts/NativeTypes.h>

namespace Coop
{
NativeEntry NativeRoute::Enter(NativeTask aTask, bool aReady)
{
    if (aReady)
        return NativeEntry::Dispatch;
    // A picker opened during admission could outlive it and pay an unchecked total.
    return aTask == NativeTask::Gift ? NativeEntry::Zero : NativeEntry::Original;
}

NativeRoute NativeRoute::Decide(const ScriptView& aView, const NativeKind& aKind, const NativePlan& aPlan,
                                uint32_t aSelf, bool aMessage, bool aPlacement, bool aMove)
{
    if (aPlan.task == NativeTask::Gift)
        return {NativePath::Gift};
    if ((aPlan.remote || aPlan.suppress) && aKind.stat != StatKind::None)
        return {NativePath::Stat};
    // A new guest query can still show a local box or a formatted HUD notice. A lost body cannot.
    if (aPlan.suppress && (aPlan.cause.personal || !aMessage))
        return {NativePath::Suppress};
    const bool guest = aView.local != aView.host;
    return {NativePath::Run, aKind.disable && aPlan.cause.personal && guest, aPlacement && guest && aSelf == 0x14,
            aMove && aSelf != 0x14, aPlan.task == NativeTask::Dress && aPlan.items.has_value()};
}

ArmorProbe NativeRoute::Equip(bool aEquipItem, bool aCaller, std::optional<bool> aArmor)
{
    if (!aEquipItem || !aCaller)
        return ArmorProbe::Ignore;
    if (!aArmor)
        return ArmorProbe::Inspect;
    return *aArmor ? ArmorProbe::Dress : ArmorProbe::Ignore;
}

StageCaller NativeRoute::Source(const NativeCall& aCall, const NativePlan& aPlan, const ScriptCause& aCause,
                                bool aActive, std::optional<uint32_t> aCaller)
{
    if (aPlan.task != NativeTask::Story || !aCall.kind.stage || !aCause.personal || aCall.bodyQuest || !aActive ||
        !aCaller)
        return StageCaller::Ignore;
    // Quest.SetStage is a script wrapper around SetCurrentStageID.
    return *aCaller == aCall.self ? StageCaller::Parent : StageCaller::Immediate;
}

bool NativeResult::Accepted() const
{
    return completed || pending;
}

NativeEffects NativeResult::Effects(const NativePlan& aPlan, const NativeKind& aKind, bool aGrant,
                                    uint32_t aGraphTarget, uint32_t aAchievement) const
{
    NativeEffects effects;
    effects.grant = Accepted() && aGrant;
    effects.changed = Accepted() && aPlan.task == NativeTask::Story;
    if (!completed)
        return effects;
    effects.achievement = aAchievement != 0;
    effects.progress = aKind.stat == StatKind::Increment && aKind.stat != aPlan.cause.guestStat;
    effects.subgraph = aGraphTarget != 0;
    effects.timer = aKind.timer.action != Registration::None;
    effects.alias = aPlan.remote && aPlan.task == NativeTask::Alias;
    return effects;
}
} // namespace Coop
