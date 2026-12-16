#include <Messages/InventoryMessages.h>
#include <algorithm>
#include <inventory/Inventory.h>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Bag.h>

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
        if (MissingSelected(item, count, aSelected))
            OnNotice(aLoop, MessageFrom<NotifyQuantity>({item, 0}));
    for (const auto& [item, count] : aSelected)
        OnNotice(aLoop, MessageFrom<NotifyQuantity>({item, count}));
}

bool Inventory::Settled(GameLoop) const
{
    return BagSettled(m_objects, {m_review, m_dropped.size(), m_originals.size(), m_readbacks.size(),
                                  m_changed.size(), m_adjustments.size(), m_edits.size(), m_clothes.size()});
}
} // namespace Coop
