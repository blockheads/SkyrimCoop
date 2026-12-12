#include <crime/rules/Alarms.h>

namespace Coop
{
bool ValidAlarm(PlayerId aSender, const Offence& aAlarm, const ActorFacts& aPlayer, const ActorFacts& aVictim,
                uint64_t aLast)
{
    if (!aPlayer.player || !aPlayer.alive || aPlayer.owner != aSender || aPlayer.body != aAlarm.player ||
        aAlarm.sequence <= aLast)
        return false;
    if (aAlarm.pickup != SubjectId{})
        return !aAlarm.lock && !aAlarm.opening && aAlarm.victim == ActorLife{};
    if (aAlarm.lock)
        return aAlarm.opening && aAlarm.lock < 0xff000000 && aAlarm.victim == ActorLife{};
    return !aAlarm.opening && aAlarm.victim.actor != SubjectId{} && !aVictim.player && aVictim.alive &&
           aVictim.body == aAlarm.victim;
}

bool CheckLock(const Offence& aAlarm, uint32_t aCaught)
{
    // Each broken pick gets a roll until this opening has been reported.
    return aAlarm.opening > aCaught;
}

WitnessDecision Witness(bool aPlayer, bool aNpc, int32_t aLevel)
{
    if (!aPlayer)
        return WitnessDecision::Native;
    return aNpc && aLevel > 0 ? WitnessDecision::Seen : WitnessDecision::Drop;
}

bool HasGrudge(bool aEnemy, bool aVictim, bool aAngry, bool aKnown)
{
    return aEnemy || aVictim || aAngry || aKnown;
}

bool IllegalTake(bool aCreated, bool aSameCell, bool aAllowed, bool aOwnerLoaded)
{
    // Permission belongs to the item. A created item can name its owner in another loaded cell.
    return !aAllowed && (aCreated ? aOwnerLoaded : aSameCell);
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
