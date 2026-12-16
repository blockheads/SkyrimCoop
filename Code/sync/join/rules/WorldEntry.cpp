#include <join/rules/Ordinary.h>
#include <join/rules/WorldEntry.h>

namespace Coop
{
bool EntryWindow::Paused() const
{
    if (install && *install != InstallPhase::Inventory && *install != InstallPhase::Finished)
        return true;
    return load == LoadResult::Requested || load == LoadResult::Pending || load == LoadResult::Reverting ||
           load == LoadResult::Failed;
}

bool EntryWindow::CanEnter(WorldId aNext, bool aUsed) const
{
    // Only an unsubmitted guest image can be superseded within this receive pass.
    return ((!host && load == LoadResult::Requested) || !Paused()) && aNext != WorldId{} && !aUsed;
}

bool EntryWindow::Follow(const Reload& aOrder, bool aUsed, ActorLife aLocal, ActorLife aSeat, EntryPhase aPhase,
                         WorldId aCurrent, bool aChatOnly, const GuestChoice* apChoice) const
{
    if (host || !CanEnter(aOrder.world, aUsed) || aOrder.body != aLocal)
        return false;
    if (!apChoice)
        return true;
    if (aLocal.actor != aSeat.actor || aLocal.life == LifeId{})
        return false;
    if (aPhase == EntryPhase::Ready)
        return true;
    if (aLocal != aSeat)
        return false;
    // The host can accept Installed and move on before Ready reaches the guest.
    if (aPhase == EntryPhase::Installed)
        return true;
    return (aPhase == EntryPhase::Waiting || aPhase == EntryPhase::Transfer) &&
           (aChatOnly || aCurrent != apChoice->world);
}

bool EntryWindow::Submit(bool aImage) const
{
    return load == LoadResult::Requested && aImage;
}

bool EntryWindow::Apply() const
{
    return install && load == LoadResult::Loaded;
}

bool EntryWindow::Reconcile(bool aSettled) const
{
    return install && aSettled;
}

bool EntryWindow::CancelOnDiscard() const
{
    return load == LoadResult::Requested;
}

LoadStep MatchLoad(LoadResult aLoading, std::optional<SaveKey> aRequested, const LoadObservation& aReport)
{
    if (aRequested != aReport.key || aLoading == LoadResult::Requested)
        return LoadStep::Ignore;
    return ResolveLoad(aLoading, aReport.result);
}

std::optional<InstallationReply> ReportInstallation(InstallPhase aPhase, bool aSettled)
{
    if (aPhase == InstallPhase::Failed)
        return InstallationReply{EntryPhase::Failed, true};
    if (aSettled && aPhase == InstallPhase::Finished)
        return InstallationReply{EntryPhase::Installed};
    return {};
}

bool AcceptBackground(bool aInput, bool aLoad, bool aInstall)
{
    return aInput && !aLoad && !aInstall;
}

StreamUse ReceiveStream(bool aHost, bool aChatOnly, bool aInput, bool aLoad, bool aInstall, bool aAhead, bool aFirst,
                        std::string_view aDigest, const EntryStatus& aEntry)
{
    if (aHost || aChatOnly)
        return StreamUse::Ignore;
    if (aAhead)
    {
        if (AcceptBackground(aInput, aLoad, aInstall))
            return StreamUse::Ahead;
        return aFirst ? StreamUse::Drop : StreamUse::Ignore;
    }
    if (aLoad || aInstall || aEntry.phase != EntryPhase::Transfer || aDigest != aEntry.digest)
        return StreamUse::Ignore;
    return StreamUse::Current;
}

EntryPhase MissingImage(bool aHasBase, bool aRetried)
{
    return aHasBase && !aRetried ? EntryPhase::MissingBase : EntryPhase::Failed;
}

bool AcceptImage(const WorldSave* apRecords, SaveKey aKey, ActorLife aBody, const std::optional<GuestChoice>& aChoice,
                 std::string_view aGame)
{
    return apRecords && MatchesGuest(*apRecords, aKey, aBody, aChoice) && CompleteGame(aGame);
}
} // namespace Coop
