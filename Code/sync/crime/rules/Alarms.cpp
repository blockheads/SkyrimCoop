#include <crime/rules/Alarms.h>
#include <limits>

namespace Coop
{
bool ValidAlarm(PlayerId aSender, const Offence& aAlarm, const ActorFacts& aPlayer, const ActorFacts& aVictim,
                uint64_t aLast)
{
    if (!aPlayer.player || !aPlayer.alive || aPlayer.owner != aSender || aPlayer.body != aAlarm.player ||
        aAlarm.sequence <= aLast)
        return false;
    if (aAlarm.lock)
        return aAlarm.opening && aAlarm.lock < 0xff000000 && aAlarm.victim == ActorLife{};
    return !aAlarm.opening && aAlarm.victim.actor != SubjectId{} && !aVictim.player && aVictim.alive &&
           aVictim.body == aAlarm.victim;
}

bool CheckLock(const Offence& aAlarm, const LockRoll& aLast)
{
    // Each broken pick gets another roll only on the same unreported opening.
    return aAlarm.opening > aLast.opening ||
           (aAlarm.opening == aLast.opening && aAlarm.lock == aLast.lock && !aLast.caught);
}

PendingWitness JudgeWitness(bool aPlayer, bool aNpc, int32_t aLevel, ActorLife aDoer)
{
    if (!aPlayer)
        return {};
    if (aNpc && aLevel > 0)
        return {WitnessDecision::Seen};
    // 37764 returns -1000 when it queues a first reading. Wait as 39631 does, but
    // a later detection result cannot establish sight at this earlier deed.
    return {WitnessDecision::Drop, aNpc && aLevel == -1000 ? aDoer : ActorLife{}};
}

Accusation DecideViolence(bool aHost, bool aPlayerAttacker, bool aPlayerVictim)
{
    if (!aHost)
        return Accusation::Ignore;
    if (!aPlayerAttacker)
        return Accusation::Native;
    return aPlayerVictim ? Accusation::Ignore : Accusation::Party;
}

WarningTarget Warned(bool aPlayerSlot, bool aThief, bool aDeparted)
{
    if (!aPlayerSlot)
        return WarningTarget::Original;
    if (aDeparted)
        return WarningTarget::Departed;
    return aThief ? WarningTarget::Thief : WarningTarget::Original;
}

bool HasGrudge(bool aEnemy, bool aVictim, bool aAngry, bool aKnown)
{
    return aEnemy || aVictim || aAngry || aKnown;
}

std::optional<TheftTarget> LooseAlarm(TheftTarget aItem, bool aCreated, bool aSameCell, uint32_t aKeeper)
{
    // 40533 changes the target, never the item's ownership. A keeper found by 41382
    // can be in another loaded cell. A placed item's alarm stays on the item.
    if (!aItem.form || aItem.owner == ItemId{} || (aCreated ? !aKeeper : !aSameCell))
        return {};
    if (aCreated)
        aItem.form = aKeeper;
    return aItem;
}

SkillUpdates SentenceLoss(const CharacterSheet& aSheet, uint32_t aLosses)
{
    // 1.7.104, 0x14078F360. A tie keeps the earlier skill. The guest's next sheet
    // replaces this projection if it practiced after the last checkpoint.
    SkillUpdates changes;
    while (changes.size() < aLosses)
    {
        float least = std::numeric_limits<float>::max();
        std::optional<uint8_t> selected;
        for (size_t i = 0; i < aSheet.skills.size(); ++i)
        {
            const auto xp = aSheet.skills[i].experience;
            if (xp > 0 && xp < least && !changes.contains(static_cast<uint8_t>(i)))
            {
                selected = static_cast<uint8_t>(i);
                least = xp;
            }
        }
        if (!selected)
            break;
        changes.emplace(*selected, 0.f);
    }
    return changes;
}

bool EvidenceTarget(HolderId aTarget, const ActorFacts& aCurrent)
{
    // A warning can wait behind a reader even as the same native reference gains a new life.
    return aTarget.object != SubjectId{} &&
           (aTarget.life == LifeId{} || (!aCurrent.player && aCurrent.body == ActorLife{aTarget.object, aTarget.life}));
}

bool Evidence(const StackKey& aItem, ItemId aOwner)
{
    return aItem.WellFormed() && !aItem.HasBinding() && aItem.owner != ItemId{} &&
           (aOwner == ItemId{} || aItem.owner == aOwner);
}

std::optional<Theft> ContainerAlarm(ActorLife aPlayer, const HolderTarget& aHolder, HolderAction aAction, ItemId aOwner,
                                    const Amount& aMoved)
{
    // A successful pickpocket is silent. Only 37423 knows whether 40654 caught the player.
    if (aMoved.delta <= 0 || aHolder.id.life != LifeId{} || aAction != HolderActions::Steal)
        return {};
    auto stack = aMoved.item;
    if (stack.owner == ItemId{})
        stack.owner = aOwner;
    if (stack.owner == ItemId{})
        return {};
    return Theft{aPlayer, aHolder.id.object, {std::move(stack), aMoved.delta}, aHolder};
}
} // namespace Coop
