#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Drops.h>

namespace Coop
{
void Inventory::Dropped(NativeDrop aRef)
{
    auto* port = m_port.Drops();
    if (!port || m_dropped.contains(aRef))
        return;
    const auto ground = port->InspectDrop(aRef);
    if (!ground || !ground->site.WellFormed() || ground->stack.item.RequiresActorState())
    {
        port->ReleaseDrop(aRef, nullptr);
        return;
    }
    m_dropped.emplace(aRef, *ground);
    StackChanged(ground->stack.item.base);
}

void Inventory::ObserveChanges(ItemId aBase, const Bag& aCurrent)
{
    // The hook and TESContainerChangedEvent describe the same loss. Split that loss once,
    // even for two drops of the same stack followed by a personal use in the same frame.
    const auto ready = [&](ItemId aItem) { return !m_readbacks.contains(aItem) && !Collecting(aItem); };
    for (auto change : LocalChanges(m_view, m_adjustments, aBase, aCurrent))
    {
        if (!ready(change.item.base))
        {
            StackChanged(change.item.base);
            continue;
        }
        for (auto it = m_dropped.begin(); change.delta < 0 && it != m_dropped.end();)
        {
            auto& [ref, ground] = *it++;
            if (!MatchesDrop(change, ground.stack))
                continue;
            const auto previous = m_change;
            ReportChange({change.item, -ground.stack.count}, {}, ground.site);
            if (previous == m_change)
                break;
            change.delta += ground.stack.count;
            m_originals.emplace(m_change, Original{ref, ground});
            m_dropped.erase(ref);
        }
        if (change.delta)
            Applied(change);
    }
    // A script can take or bind the new reference before we read the bag. No proven loss,
    // no shared object. Let Skyrim continue handling the private reference.
    std::erase_if(m_dropped, [&](const auto& aRow) {
        const auto base = aRow.second.stack.item.base;
        return (aBase == ItemId{} || aBase == base) && ready(base) && m_port.Drops()->ReleaseDrop(aRow.first, nullptr);
    });
}

DropRead Inventory::InstallDrop(const LooseItem& aItem)
{
    auto* port = m_port.Drops();
    if (!port)
        return {};
    const auto& origin = *aItem.drop;
    if (origin.player != m_view.player)
        return port->PlaceDrop(aItem, {});
    const auto* own = Find(m_originals, origin.change);
    if (!own || own->ground.stack != Quantity{aItem.item, aItem.count} || own->ground.site != origin.site)
        return {};
    const auto placed = port->PlaceDrop(aItem, own->ref);
    if (placed.state == DropState::Bound)
        m_originals.erase(origin.change);
    else if (placed.state == DropState::Failed)
        m_originals.at(origin.change).failure = Reason::TransferFailed;
    return placed;
}

void Inventory::PresentDrops(HostInventory* apHost)
{
    if (apHost)
        apHost->PublishDrops(*this);
    std::erase_if(m_originals, [&](const auto& aRow) {
        const auto& original = aRow.second;
        if (!original.failure)
            return false;
        const auto* withdraw = *original.failure == Reason::Insufficient ? &original.ground.stack : nullptr;
        return m_port.Drops()->ReleaseDrop(original.ref, withdraw);
    });
    std::erase_if(m_landings, [&](const auto& aRow) {
        const auto& [id, item] = aRow;
        if (apHost && apHost->m_images.contains(id))
            return true; // The host already put it on the floor before publishing.
        const auto& origin = *item.drop;
        // A receipt can follow the first notice in the same frame. Bind an existing original
        // or image for cleanup, but never create a copy of an already taken item.
        if (!m_view.objects.at(id).present && !origin.image && origin.player != m_view.player)
            return true;
        const auto placed = InstallDrop(item);
        if (placed.state == DropState::Unloaded)
            return false;
        if (placed.state == DropState::Bound)
        {
            if (apHost)
                apHost->RememberImage(id, placed.form);
            if (auto* work = Find(m_objects, id))
            {
                work->waiting = false;
                if (work->placement == Placement::Unloaded)
                    work->placement = Placement::Pending;
            }
        }
        return true;
    });
}
} // namespace Coop
