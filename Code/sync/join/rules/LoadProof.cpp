#include <join/rules/Arrival.h>
#include <join/rules/LoadProof.h>

namespace Coop
{
bool MatchesTransfer(std::string_view aFile, std::string_view aExpected)
{
    // 35728 accepts the stem. 442580 on 1.7.104 gives us the full leaf, including ".ess".
    if (aFile.ends_with(".ess"))
        aFile.remove_suffix(4);
    return !aExpected.empty() && aFile == aExpected;
}

LoadProof ObserveLoad(LoadProof aProof, const LoadEvent& aEvent, std::string_view aStem, std::string_view aExpected)
{
    switch (aEvent.kind)
    {
    case LoadEvent::Started:
        aProof.nameMatches = !aProof.entered && MatchesTransfer(aEvent.file, aStem);
        aProof.entered = true;
        break;
    case LoadEvent::Preparing:
        aProof.prepared = true;
        break;
    case LoadEvent::Finished:
        aProof.finished = !aProof.finished.has_value() && aEvent.success;
        break;
    case LoadEvent::World:
        aProof.world = true;
        break;
    case LoadEvent::Records:
        if (!aStem.empty())
            aProof.recordsMatch = !aProof.recordsMatch.has_value() && aProof.prepared &&
                                  aEvent.record.Status() == LoadStatus::Present && *aEvent.record.bytes == aExpected;
        break;
    case LoadEvent::Revert:
        break;
    }
    return aProof;
}

namespace
{
LoadResult CheckLoad(const LoadProof& aProof, bool aReady, bool aExpired, bool aMainMenu, bool aTransfer)
{
    if (!aProof.prepared)
    {
        if (aProof.finished)
            return aProof.world ? LoadResult::Failed : LoadResult::Refused;
        return aExpired ? LoadResult::Failed : LoadResult::Pending;
    }
    // After PrepareForLoad a large save can legitimately take minutes. Keep its files until the load ends.
    if (aMainMenu)
        return LoadResult::Failed;
    if (!aProof.finished)
        return LoadResult::Reverting;
    if (!*aProof.finished || (aTransfer && !aProof.nameMatches) || aProof.recordsMatch == false)
        return LoadResult::Failed;
    if (!aProof.world || !aReady)
        return aExpired ? LoadResult::Failed : LoadResult::Reverting;
    // The serialization callbacks have run by the time the world is playable.
    return aTransfer && !aProof.recordsMatch ? LoadResult::Failed : LoadResult::Loaded;
}
} // namespace

LoadResult CheckTransfer(const LoadProof& aProof, bool aReady, bool aExpired, bool aMainMenu)
{
    return CheckLoad(aProof, aReady, aExpired, aMainMenu, true);
}

LoadResult CheckHostLoad(const LoadProof& aProof, bool aReady, bool aExpired, bool aMainMenu)
{
    return CheckLoad(aProof, aReady, aExpired, aMainMenu, false);
}

BackupSource PlanBackup(bool aBackup, bool aLoad, bool aDisplaced, LoadStatus aRecords)
{
    if (aBackup || aLoad || aDisplaced || aRecords == LoadStatus::Invalid)
        return BackupSource::Refuse;
    return aRecords == LoadStatus::Present ? BackupSource::Archive : BackupSource::Solo;
}

std::shared_ptr<const std::string> BackupProof(const std::shared_ptr<const std::string>& aOriginal)
{
    return aOriginal ? aOriginal : std::make_shared<const std::string>("Solo");
}

bool ConfirmBackup(const NativeSave* apFiles, std::string_view aExpected)
{
    return apFiles && ReadCoSave(apFiles->coSave) == aExpected;
}

bool AwaitingLoad(LoadResult aResult)
{
    return aResult == LoadResult::Pending || aResult == LoadResult::Reverting;
}

ReturnAction PlanReturn(LoadResult aResult, bool aIdle, uint64_t aSince, uint64_t aNow)
{
    // After submission, only the proof of the native load owns the deadline.
    if (aResult != LoadResult::Playing)
        return ReturnAction::Finish;
    if (Expired(aSince, aNow))
        return ReturnAction::Expire;
    return aIdle ? ReturnAction::Submit : ReturnAction::Wait;
}

LoadResult CompleteReturn(LoadResult aResult, bool aIdentity)
{
    if (aResult == LoadResult::Loaded && aIdentity)
        return LoadResult::Loaded;
    return aResult == LoadResult::Refused ? aResult : LoadResult::Failed;
}

bool CanSubmitLoad(bool aLoading, SaveKey aKey, bool aBackup, bool aRecords)
{
    return !aLoading && (aKey != SaveKey{} || aBackup) && aRecords;
}

bool RecoverArchive(LoadResult aResult, uint32_t aVersion)
{
    return aResult == LoadResult::Loaded && aVersion == kInterruptedWorldVersion;
}

bool DetachTransfer(std::optional<std::string_view> aStem)
{
    // Late callbacks are still consumed by the native attempt after its visit has gone.
    return aStem && !aStem->empty();
}

LoadEffects OnLoadEvent(LoadEvent::Kind aKind, bool aTransfer, SaveKey aKey, const LoadProof* apProof)
{
    const bool clear = !aTransfer && (aKind == LoadEvent::Preparing || (aKind == LoadEvent::Revert && !apProof));
    return {!aTransfer && aKind == LoadEvent::Started, clear && apProof && apProof->entered, clear,
            aKind == LoadEvent::Finished && apProof && !apProof->finished,
            aKind == LoadEvent::Preparing && aKey != SaveKey{},
            !aTransfer && aKind == LoadEvent::Records && apProof && apProof->prepared};
}

LoadReport ReportLoad(SaveKey aKey, LoadResult aPrevious, LoadResult aCurrent, bool aAttached, bool aDetached)
{
    if (aKey == SaveKey{})
        return {.backup = true};
    const bool detached = aDetached || !aAttached;
    const bool publish = !detached && aCurrent != aPrevious;
    return {false, detached, publish, publish && aCurrent == LoadResult::Loaded};
}

bool AdoptGuest(SaveKey aKey, const WorldSave* apProjection)
{
    return apProjection && apProjection->key == aKey && apProjection->characters.size() == 1 &&
           apProjection->player == apProjection->characters.front().id;
}
} // namespace Coop
