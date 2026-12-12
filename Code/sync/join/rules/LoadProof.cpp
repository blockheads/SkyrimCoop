#include <join/rules/LoadProof.h>

namespace Coop
{
LoadResult CheckTransfer(const LoadProof& aProof, bool aReady, bool aExpired)
{
    if (aProof.finished && !aProof.prepared)
        return aProof.world ? LoadResult::Failed : LoadResult::Refused;
    if (aProof.prepared && aProof.finished == false)
        return LoadResult::Failed;
    if (aProof.recordsMatch == false)
        return LoadResult::Failed;
    if (aProof.started && aProof.finished == true && aProof.prepared && aProof.world && aProof.recordsMatch == true &&
        aReady)
        return LoadResult::Loaded;
    if (aExpired)
        return LoadResult::Failed;
    return aProof.prepared ? LoadResult::Reverting : LoadResult::Pending;
}
} // namespace Coop
