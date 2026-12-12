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
    if (!port || !aItem.drop || !Quantity{aItem.item, aItem.count}.ValidDrop())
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
        const auto& stack = original.ground.stack;
        const bool recover = stack.item.HasBinding();
        const auto* withdraw = recover || *original.failure == Reason::Insufficient ? &stack : nullptr;
        if (!m_port.Drops()->ReleaseDrop(original.ref, withdraw))
            return false;
        if (recover)
            StackChanged(stack.item.base);
        return true;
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
}
} // namespace Coop
