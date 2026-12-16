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
} // namespace Coop
