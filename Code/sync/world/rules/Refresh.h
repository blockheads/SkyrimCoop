#pragma once
#include <utility>
#include <world/rules/Changes.h>

namespace Coop
{

struct RefreshWait
{
    ObjectUse request;
    uint64_t due{};
    unsigned retries{};
    bool cellProbe{}; // Keep the wake reason until the read gets its turn in the frame budget.
};
struct RefreshLookup
{
    RefreshWait row;
    bool evict{};
};
struct RefreshRetry
{
    RefreshWait row;
    bool read{}, probe{};
};
struct WorldPending
{
    size_t grants{}, orders{}, points{}, commands{}, moves{};
};

[[nodiscard]] std::optional<ObjectHistory> DescribeRefresh(PlayerId aHost, ActionId aCompleted,
                                                           const ObjectOrder& aOrder, const ObjectFacts& aHere,
                                                           const ObjectHistory* apOld);
[[nodiscard]] bool SameRefresh(const RefreshWait& aRow, const ObjectUse& aUse);
[[nodiscard]] std::optional<RefreshWait> MergeRefresh(RefreshWait aRow, const ObjectUse& aUse, uint64_t aFrame);
[[nodiscard]] RefreshLookup MissingRefresh(const ObjectUse& aUse, uint64_t aFrame, size_t aPending);
[[nodiscard]] bool ScanRefreshes(size_t aGuests, size_t aAppeared, size_t aCells, uint64_t aNext, uint64_t aFrame);
[[nodiscard]] RefreshRetry RetryRefresh(RefreshWait aRow, uint64_t aFrame, bool aAppeared, bool aExactCell,
                                        bool aCellLoad, size_t aReady);
[[nodiscard]] bool ReadRestChests(ActionId aCompleted);
[[nodiscard]] std::optional<PlayerId> RetiringReader(const std::pair<ActorLife, PlayerId>* apPlayer, ActorLife aLife);
[[nodiscard]] bool CurrentOrder(const ObjectOrder& aOrder, const std::pair<ActorLife, PlayerId>* apPlayer);
[[nodiscard]] bool WorldSettled(const WorldPending& aPending);
} // namespace Coop
