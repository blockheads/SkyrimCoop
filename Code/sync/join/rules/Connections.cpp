#include <join/rules/Arrival.h>
#include <join/rules/Connections.h>

namespace Coop
{
namespace
{
bool HandshakeExpired(uint64_t aSince, uint64_t aNow)
{
    return aNow >= aSince && aNow - aSince >= 15000;
}
} // namespace

GuestTimer AdvanceGuest(GuestStatus aGuest, WorldId aReceiving, std::optional<uint64_t> aSince, uint64_t aNow)
{
    if (!aGuest.connected || aGuest.choosing || aGuest.playing || aGuest.waiting ||
        (aGuest.world && InstallingEntry(aGuest.phase, aGuest.load)))
        return {aReceiving};
    // Only an accepted world change starts a new transfer budget.
    if (aGuest.world && *aGuest.world != aReceiving)
    {
        aReceiving = *aGuest.world;
        aSince = aNow;
    }
    const auto start = aSince.value_or(aNow);
    return {aReceiving, start, aGuest.selected ? Expired(start, aNow) : HandshakeExpired(start, aNow)};
}

HostHandshake AdvanceJoin(PendingJoin aJoin, WorldId aWorld, bool aCanReceive, uint64_t aNow)
{
    if (!aJoin.account)
        return HandshakeExpired(aJoin.since, aNow) ? HostHandshake::Timeout : HostHandshake::Wait;
    if (aJoin.selected && Expired(aJoin.since, aNow))
        return HostHandshake::Timeout;
    if (aJoin.offered != aWorld)
        return HostHandshake::Offer;
    if (!aJoin.selected || (aJoin.queued && !aCanReceive))
        return HostHandshake::Wait;
    return HostHandshake::Admit;
}

AdmissionResult AdmitChoice(bool aCanReceive, bool aRecord, std::optional<bool> aEntered)
{
    if (!aCanReceive)
        return AdmissionResult::Queue;
    if (!aRecord || aEntered == false)
        return AdmissionResult::Busy;
    return aEntered ? AdmissionResult::Entered : AdmissionResult::Attempt;
}

Replacement ReplacingWorld(bool aReplaced, LoadResult aLoad)
{
    if (!aReplaced)
        return Replacement::None;
    if (aLoad == LoadResult::Pending || aLoad == LoadResult::Reverting)
        return Replacement::Wait;
    return Replacement::Close;
}

bool AbandonOnClose(bool aReplaced, LoadResult aLoad)
{
    return aReplaced || aLoad == LoadResult::Reverting;
}

bool ClearEntryFade(EntryPhase aPhase, LoadResult aLoad)
{
    return aLoad == LoadResult::Refused && aPhase == EntryPhase::Refused;
}

bool ArmGuestLoot(bool aHosting, LoadResult aLoad, LootWorld aLoot)
{
    return !aHosting && aLoad == LoadResult::Requested && aLoot == LootWorld::Home;
}

FrameInput BeforeUpdate(bool aReplacing, bool aInParty, bool aResumeBag, bool aAccepting)
{
    const bool deliver = !aReplacing && aInParty;
    return {!deliver || aResumeBag || !aAccepting, deliver, !aResumeBag};
}

UpdatedInput AfterUpdate(bool aAccepting, WorldId aEarlier, WorldId aCurrent, bool aReplacing, LoadResult aLoad)
{
    return {!aAccepting, aCurrent != aEarlier || (aReplacing && aLoad == LoadResult::Loaded)};
}
} // namespace Coop
