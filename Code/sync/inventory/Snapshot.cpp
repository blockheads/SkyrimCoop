#include <Messages/InventoryMessages.h>
#include <algorithm>
#include <inventory/Inventory.h>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Objects.h>

namespace Coop
{
void Inventory::ResumeLocal(const Bag& aIntroduced, const Bag& aCurrent)
{
    for (const auto& [item, count] : aIntroduced)
    {
        // OpenHost seeded the bag before NetworkGame's first free read. A grant may already
        // have changed this stack while a menu held the reader.
        m_view.amounts.try_emplace(item, count);
        if (item.HasBinding() && count)
            m_marks.insert(item);
    }
    for (const auto& change : StackChanges(aIntroduced, aCurrent))
        Applied(change);
    m_dirty = true;
}

void Inventory::InstallBag(GameLoop aLoop, const Bag& aSelected, const Bag& aLoaded)
{
    // Native load installs the host's bag. Missing rows are also authoritative.
    for (const auto& [item, count] : aLoaded)
        if (count && !aSelected.contains(item))
            OnNotice(aLoop, MessageFrom<NotifyQuantity>({item, 0}));
    for (const auto& [item, count] : aSelected)
        OnNotice(aLoop, MessageFrom<NotifyQuantity>({item, count}));
}

bool Inventory::Settled(GameLoop) const
{
    const bool pending = std::ranges::any_of(m_objects, [](const auto& aRow) { return BlocksSave(aRow.second); });
    return !pending && !m_review && m_dropped.empty() && m_originals.empty() && m_readbacks.empty() &&
           m_changed.empty() && m_adjustments.empty() && m_edits.empty() && m_clothes.empty();
}
} // namespace Coop
