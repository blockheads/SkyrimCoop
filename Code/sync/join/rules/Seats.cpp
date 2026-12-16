#include <join/rules/Arrival.h>
#include <join/rules/Seats.h>
#include <join/rules/Talents.h>

namespace Coop
{
std::optional<OfflineRoster> OpenHostRoster(WorldId aWorld, ActorLife aLocal, const Character& aHost,
                                            const WorldSave* apRecords)
{
    if (aWorld == WorldId{} || aHost.body != aLocal || !aHost.account || !aHost.sheet || !CanApplyTalents(*aHost.sheet))
        return {};
    OfflineRoster offline;
    if (!apRecords)
        return offline;
    if (!ValidSave(*apRecords) || (apRecords->player != CharacterId{} && apRecords->player != aHost.id))
        return {};
    for (const auto& saved : apRecords->characters)
    {
        if (saved.id != aHost.id)
            offline.emplace(saved.id, saved);
        else if (saved.account != aHost.account)
            return {};
    }
    return offline;
}

bool AcceptProgress(uint64_t aAccount, CharacterId aCharacter, ActorLife aCurrent, CharacterId aId, ActorLife aBody)
{
    return aAccount && aCharacter == aId && aCurrent == aBody;
}

AdmissionPath SelectAdmission(bool aSaves, bool aActor, bool aReturning, bool aWiped)
{
    if (!aSaves || !aActor || aReturning)
        return AdmissionPath::Refuse;
    return aWiped ? AdmissionPath::Wait : AdmissionPath::EnterAndInterruptRest;
}

bool CanReceiveSeat(bool aPaused, bool aReturning, bool aCapturing, bool aWiped)
{
    return !aPaused && !aReturning && (!aCapturing || aWiped);
}

std::optional<uint64_t> StartSeat(CharacterId aId, CharacterPresence aPresence, bool aSeed, bool aActor,
                                  bool aReturning, size_t aHistory)
{
    if (aId == CharacterId{} || aPresence.Reserved() || !aSeed || !aActor || aReturning)
        return {};
    return aHistory;
}

bool FollowAtEntry(const Character* apVisitor)
{
    return !apVisitor || !apVisitor->position;
}

std::optional<EntryPhase> SeatFailure(bool aAvailable)
{
    if (!aAvailable)
        return EntryPhase::Failed;
    return {};
}

InstalledSeat RestoreSeat(const Character& aCharacter)
{
    return {!aCharacter.alive};
}

std::optional<PlayerId> RestoredBodyWriter(BodyPhase aPhase, PlayerId aHost)
{
    if (aPhase == BodyPhase::Loose)
        return aHost;
    return {};
}

SeatDeparture LeaveSeat(PlayerId aPlayer, PlayerId aLocal, bool aTransfer, bool aPlaying)
{
    if (aPlayer == aLocal)
        return SeatDeparture::Ignore;
    // A native removal may still have to reach the bag. Settle fines before detaching an active player.
    if (aTransfer)
        return SeatDeparture::Defer;
    return aPlaying ? SeatDeparture::Settle : SeatDeparture::Remove;
}

InterruptedVisit OnHostReload(VisitPath aPath, bool aKept)
{
    if (aKept)
        return {};
    return {EntryPhase::Failed, aPath == VisitPath::Joining};
}

bool NativeReady(NativeWork aLocal, std::optional<HostWork> aHost)
{
    if (!aLocal.inventory || !aLocal.scripts || !aLocal.kills || aLocal.question)
        return false;
    return !aHost ||
           (aHost->pairs && aHost->holders && aHost->objects && aHost->crime && aHost->localCrime && aHost->rewards);
}

SeatRequest SelectSeatRequest(bool aPlaying, bool aAlarm, bool aHolder)
{
    if (!aPlaying)
        return SeatRequest::Ignore;
    if (aAlarm)
        return SeatRequest::Offence;
    return aHolder ? SeatRequest::Holder : SeatRequest::Ignore;
}
} // namespace Coop
