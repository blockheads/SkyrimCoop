#include <algorithm>
#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Drops.h>

namespace Coop
{
void Inventory::Dropped(NativeDrop aRef)
{
    auto* port = m_port.Drops();
    if (!port || m_dropped.contains(aRef))
        return;
    const auto ground = port->InspectDrop(aRef);
    if (!ground || !ground->site.WellFormed() || !ground->stack.ValidDrop())
    {
        port->ReleaseDrop(aRef, nullptr);
        return;
    }
    m_dropped.emplace(aRef, *ground);
    StackChanged(ground->stack.item.base);
}

DropRead Inventory::InstallDrop(const LooseItem& aItem)
{
    auto* port = m_port.Drops();
    const Quantity stack{aItem.item, aItem.count};
    if (!port || !aItem.drop || !stack.ValidDrop())
        return {};
    const auto& origin = *aItem.drop;
    auto own = m_originals.end();
    if (origin.player == m_view.player)
    {
        own = m_originals.find(origin.change);
        if (own == m_originals.end() || own->second.ground.stack != stack || own->second.ground.site != origin.site)
            return {};
    }
    else if (aItem.item.HasBinding() && !origin.image)
    {
        // Another player put down the party's only list while ours was already on the floor.
        // Wait for our debit and answer. Reuse the exact original before recovering refused drops.
        const auto alias = aItem.item.alias;
        if (std::ranges::any_of(m_dropped, [=](const auto& row) { return row.second.stack.item.alias == alias; }))
            return {DropState::Unloaded};
        own = std::ranges::find_if(m_originals, [=](const auto& row) {
            return row.second.ground.stack.item.alias == alias;
        });
        if (own != m_originals.end())
        {
            if (!own->second.failure || own->second.ground.stack != stack)
                return {DropState::Unloaded};
            if (own->second.ground.site != origin.site)
            {
                // Recover the genuine list and drop at the accepted site before the next bag observation.
                if (!port->ReleaseDrop(own->second.ref, &stack))
                    return {DropState::Unloaded};
                m_originals.erase(own);
                StackChanged(stack.item.base);
                return port->PlaceDrop(aItem, {});
            }
        }
    }
    if (own == m_originals.end())
        return port->PlaceDrop(aItem, {});
    const auto placed = port->PlaceDrop(aItem, own->second.ref);
    if (placed.state == DropState::Bound)
        m_originals.erase(own);
    else if (placed.state == DropState::Failed)
        own->second.failure = Reason::TransferFailed;
    return placed;
}

void Inventory::PresentDrops(HostInventory* apHost)
{
    if (apHost)
        apHost->PublishDrops(*this);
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
            if (item.item.HasBinding() && !origin.image)
                StackChanged(item.item.base);
            if (auto* work = Find(m_objects, id))
            {
                work->waiting = false;
                if (work->placement == Placement::Unloaded)
                    work->placement = Placement::Pending;
            }
        }
        return true;
    });
    std::erase_if(m_originals, [&](const auto& aRow) {
        const auto& original = aRow.second;
        if (!original.failure)
            return false;
        const auto& stack = original.ground.stack;
        const bool recover = stack.item.HasBinding();
        const auto* withdraw = recover || *original.failure == Reason::Insufficient ? &stack : nullptr;
        if (!m_port.Drops()->ReleaseDrop(original.ref, withdraw))
            return false;
        if (recover)
            StackChanged(stack.item.base);
        return true;
    });
}
} // namespace Coop
