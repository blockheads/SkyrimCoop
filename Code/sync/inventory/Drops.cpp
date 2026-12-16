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
    if (!TrackDrop(ground) || !ground)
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
    const auto plan = PlanLanding(aItem, m_view.player, port != nullptr, m_dropped, m_originals);
    if (plan.step == DropLanding::Invalid || !port)
        return {};
    if (plan.step == DropLanding::Wait)
        return {DropState::Unloaded};
    if (plan.step == DropLanding::Place)
        return port->PlaceDrop(aItem, {});
    const auto own = m_originals.find(plan.change);
    if (own == m_originals.end())
        return {};
    if (plan.step == DropLanding::Recover)
    {
        const Quantity stack{aItem.item, aItem.count};
        if (!port->ReleaseDrop(own->second.ref, &stack))
            return {DropState::Unloaded};
        m_originals.erase(own);
        StackChanged(stack.item.base);
        return port->PlaceDrop(aItem, {});
    }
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
        if (SkipLanding(item, m_view.player, m_view.objects.at(id).present, apHost && apHost->m_images.contains(id)))
            return true;
        const auto placed = InstallDrop(item);
        auto* work = Find(m_objects, id);
        const auto plan = AfterLanding(item, placed.state, work ? work->placement : Placement::None);
        if (plan.retry)
            return false;
        if (plan.wake)
        {
            if (apHost)
                apHost->RememberImage(id, placed.form);
            if (plan.refresh)
                StackChanged(item.item.base);
            if (work)
            {
                work->waiting = false;
                work->placement = plan.placement;
            }
        }
        return true;
    });
    std::erase_if(m_originals, [&](const auto& aRow) {
        const auto& original = aRow.second;
        const auto step = ResolveOriginal(original);
        if (step == DropCleanup::Keep)
            return false;
        const auto& stack = original.ground.stack;
        const auto* withdraw = step == DropCleanup::Release ? nullptr : &stack;
        if (!m_port.Drops()->ReleaseDrop(original.ref, withdraw))
            return false;
        if (step == DropCleanup::Recover)
            StackChanged(stack.item.base);
        return true;
    });
}
} // namespace Coop
