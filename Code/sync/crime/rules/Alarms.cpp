#include <crime/CrimeCallTypes.h>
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

bool AcceptAlarm(PlayerId aHost, PlayerId aSender, const Offence& aAlarm, const ActorFacts& aPlayer,
                 const ActorFacts& aVictim, uint64_t aLast)
{
    // The real player's 37423 and 51981 already run on the host.
    return aSender != aHost && ValidAlarm(aSender, aAlarm, aPlayer, aVictim, aLast);
}

Accusation DecideViolence(bool aHost, bool aPlayerAttacker, bool aPlayerVictim)
{
    if (!aHost)
        return Accusation::Ignore;
    if (!aPlayerAttacker)
        return Accusation::Native;
    return aPlayerVictim ? Accusation::Ignore : Accusation::Party;
}

Accusation DecideTheft(const TheftCall& aCall)
{
    if (aCall.thief == Suspect::OtherPlayer)
        return Accusation::Ignore;
    if (aCall.thief != Suspect::Here)
        return Accusation::Native;
    // A container menu's accumulated value is speculative. Only credited lists raise that alarm.
    // On a guest the accepted pickup carries the taking player's permission.
    if (!aCall.playing || !aCall.host || (aCall.menuTotal && !aCall.replaying))
        return Accusation::Ignore;
    return Accusation::Party;
}

Accusation DecideCaughtPicking(bool aHost, bool aPlaying, Suspect aVictim)
{
    if (!aPlaying || aVictim != Suspect::Npc)
        return Accusation::Ignore;
    return aHost ? Accusation::Party : Accusation::Report;
}

Accusation DecideSighting(bool aHost, bool aPlaying, Suspect aDoer)
{
    if (!aHost || !aPlaying)
        return Accusation::Ignore;
    return aDoer == Suspect::Here || aDoer == Suspect::OtherPlayer ? Accusation::Party : Accusation::Native;
}

bool CanAlarm(const AlarmSite& aSite)
{
    // Witnesses are searched around the thief, who may have left since the deed.
    return aSite.playing && aSite.thief && aSite.target && aSite.sameCell;
}

uint32_t AlarmKeeper(const KeeperFacts& aKeeper)
{
    return aKeeper.loaded && aKeeper.who == Suspect::Npc ? aKeeper.form : 0;
}

bool CountsOpening(bool aHost, bool aPlaying)
{
    return !aHost && aPlaying;
}

LockStep DecideLock(const LockAttempt& aAttempt)
{
    if (!aAttempt.playing)
        return LockStep::Ignore;
    if (aAttempt.host)
        return LockStep::Party;
    if (!aAttempt.opening)
        return LockStep::Ignore;
    if (aAttempt.caught == aAttempt.opening)
        return LockStep::Caught;
    return aAttempt.lock && aAttempt.lock < 0xff000000 ? LockStep::Report : LockStep::Ignore;
}

bool AcceptsCaught(uint32_t aOpening, uint32_t aReply)
{
    // The player can have opened another lock while the host answered.
    return aOpening == aReply;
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

std::optional<Theft> PickupAlarm(PlayerId aHost, const Taken& aTaken, ActorLife aPlayer)
{
    // The host's actual 40533 raises its own alarm. Judge the guest's grant before the host deletes the ref.
    if (!aTaken.theft || aTaken.winner == aHost || aTaken.stack.item.HasBinding())
        return {};
    return Theft{aPlayer, aTaken.object, aTaken.stack, {}};
}

bool WithdrawsAlarm(std::optional<PlayerId> aProposer, PlayerId aLeaving)
{
    // An accepted pickup is already in the departing character's bag.
    return aProposer == aLeaving;
}
} // namespace Coop
