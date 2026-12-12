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

LoadResult CheckTransfer(const LoadProof& aProof, bool aReady, bool aExpired)
{
    if (aProof.finished && !aProof.prepared)
        return aProof.world ? LoadResult::Failed : LoadResult::Refused;
    if (aProof.finished && (!aProof.nameMatches || !*aProof.finished))
        return LoadResult::Failed;
    if (aProof.recordsMatch == false)
        return LoadResult::Failed;
    if (aProof.finished && aProof.world && aProof.recordsMatch == true && aReady)
        return LoadResult::Loaded;
    if (aExpired)
        return LoadResult::Failed;
    return aProof.prepared ? LoadResult::Reverting : LoadResult::Pending;
}
} // namespace Coop
