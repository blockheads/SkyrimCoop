#include <Values/StackKey.h>
#include <algorithm>
#include <inventory/StackTypes.h>

namespace Coop
{
int32_t StackCounts::Total() const
{
    // 16059 leaves the leveled list behind at zero. Never apply 16108's fallback to one.
    // A larger base still saturates even after the most negative possible delta.
    const int64_t authored = rolled ? 0 : static_cast<int64_t>(std::min<uint64_t>(base, UINT32_MAX));
    return static_cast<int32_t>(std::clamp<int64_t>(authored + delta, 0, INT32_MAX));
}

ListShare CountList(int32_t aRemaining, int32_t aReported, const StackKey* apItem)
{
    // Even an unreadable list consumes its share. A quest alias can only move whole.
    if (aRemaining <= 0)
        return {};
    const int32_t used = std::clamp(aReported, 0, aRemaining);
    const bool whole = used == aReported;
    return {apItem && (whole || !apItem->HasBinding()) ? used : 0, aRemaining - used};
}
} // namespace Coop
