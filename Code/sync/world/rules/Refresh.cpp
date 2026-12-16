#include <world/rules/Activation.h>
#include <world/rules/Refresh.h>
#include <world/rules/State.h>

namespace Coop
{

std::optional<ObjectHistory> DescribeRefresh(PlayerId aHost, ActionId aCompleted, const ObjectOrder& aOrder,
                                             const ObjectFacts& aHere, const ObjectHistory* apOld)
{
    if (aHost == aOrder.player)
        return {};
    // A guest may still have a recorded edit whose flag the host cleared on returning to default.
    const auto& use = aOrder.use;
    const auto requested = use.verb == ObjectVerb::Refresh ? use.observed : 0u;
    const auto rest = use.verb == ObjectVerb::Refresh ? use.seen : ActionId{};
    if (rest != ActionId{} && rest != aCompleted)
        return {};
    const auto known = rest != ActionId{} && apOld ? apOld->latest.fields : 0u;
    const auto fields = Applicable(aHere, aHere.recorded | requested | known | ObjectFlags | ObjectLocked | ObjectOpen |
                                              ObjectHarvest | ObjectHealth) &
                        ~ObjectGraph;
    ObjectHistory current = apOld ? *apOld : ObjectHistory{};
    const ObjectReport observed{use.id, aHere.base, current.latest.used, fields, aHere.state};
    MergeObject(current.latest, observed);
    current.address = aHere.address;
    current.latest.rest = rest;
    if (rest != ActionId{})
        current.latest.recorded = aHere.recorded;
    if (aHere.recorded & ObjectGraph)
        current.animated = true;
    return current;
}

bool SameRefresh(const RefreshWait& aRow, const ObjectUse& aUse)
{
    return aRow.request.id == aUse.id && aRow.request.player == aUse.player && aRow.request.seen == aUse.seen;
}

std::optional<RefreshWait> MergeRefresh(RefreshWait aRow, const ObjectUse& aUse, uint64_t aFrame)
{
    if (!SameRefresh(aRow, aUse))
        return {};
    // A second attachment can expose another change the host has already cleared.
    aRow.request.observed |= aUse.observed;
    return RefreshWait{aRow.request, aFrame};
}

RefreshLookup MissingRefresh(const ObjectUse& aUse, uint64_t aFrame, size_t aPending)
{
    // One guest walking through many cells cannot evict another guest's reads.
    constexpr size_t perGuest = 256;
    return {{aUse, NextRefreshRead(aFrame, 0), 1}, aPending == perGuest};
}

bool ScanRefreshes(size_t aGuests, size_t aAppeared, size_t aCells, uint64_t aNext, uint64_t aFrame)
{
    return aGuests && (aAppeared || aCells || aNext <= aFrame);
}

RefreshRetry RetryRefresh(RefreshWait aRow, uint64_t aFrame, bool aAppeared, bool aExactCell, bool aCellLoad,
                          size_t aReady)
{
    if (aAppeared || aExactCell)
        aRow = {aRow.request, aFrame};
    else if (aCellLoad && ProbeOnCellLoad(aRow.request.observed, aRow.due))
    {
        // 19146 fires even when some references never get 3D. Exact matches get this frame's budget.
        aRow.due = aFrame + 1;
        aRow.cellProbe = true;
    }
    constexpr size_t budget = 8;
    if (aRow.due > aFrame || aReady >= budget)
        return {aRow};
    const bool probe = aRow.cellProbe;
    aRow.cellProbe = false;
    aRow.due = NextRefreshRead(aFrame, aRow.retries);
    if (aRow.due != UINT64_MAX)
        ++aRow.retries;
    return {aRow, true, probe};
}

bool ReadRestChests(ActionId aCompleted)
{
    return aCompleted != ActionId{};
}

std::optional<PlayerId> RetiringReader(const std::pair<ActorLife, PlayerId>* apPlayer, ActorLife aLife)
{
    if (apPlayer && apPlayer->first == aLife)
        return apPlayer->second;
    return {};
}

bool CurrentOrder(const ObjectOrder& aOrder, const std::pair<ActorLife, PlayerId>* apPlayer)
{
    return apPlayer && apPlayer->first == aOrder.use.player && apPlayer->second == aOrder.player;
}

bool WorldSettled(const WorldPending& aPending)
{
    // Sleeping private reads and visual work never hold up an authoritative save.
    return !aPending.grants && !aPending.orders && !aPending.points && !aPending.commands && !aPending.moves;
}
} // namespace Coop
