#include <Messages/InventoryMessages.h>
#include <Values/WorldSave.h>
#include <algorithm>
#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Objects.h>

namespace Coop
{
SavedInventory HostInventory::Snapshot(GameLoop) const
{
    SavedInventory result;
    for (const auto& [id, item] : m_objects)
    {
        auto& saved = result.objects.emplace_back(item);
        if (saved.drop)
            if (const auto* form = Find(m_images, id))
                saved.drop->image = *form;
    }
    for (const auto& [id, list] : m_aliases)
        result.aliases.push_back(list);
    for (const auto& [key, listing] : m_stock)
        result.stock.push_back({key.merchant, key.item, listing.revision, listing.count, m_tills.at(key.merchant)});
    return result;
}

void HostInventory::RestoreDrops(GameLoop, const SavedInventory& aInventory)
{
    for (auto item : aInventory.objects)
        if (item.drop && item.present)
        {
            item.grip.reset();
            item.pose.action = {};
            Place(item);
        }
}

void HostInventory::Restore(GameLoop, const SavedInventory& aInventory)
{
    for (auto item : aInventory.objects)
    {
        item.grip.reset();
        item.pose.action = {};
        Place(item);
    }
    for (const auto& list : aInventory.aliases)
        RegisterAlias(list);
    for (const auto& offer : aInventory.stock)
    {
        m_stock[{offer.merchant, offer.item}] = {offer.count, offer.revision};
        m_tills[offer.merchant] = offer.till;
    }
}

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

bool HostInventory::Accounted(GameLoop, const Inventory& aLocal) const
{
    // The host's applied amounts travel through loopback too. An unrelated stream need never be idle.
    const auto* last = Find(m_reports, m_host);
    if ((last ? *last : 0) != aLocal.m_change || !m_pending.empty() || !m_payments.empty() || !m_drops.empty())
        return false;
    const auto& view = aLocal.m_view;
    for (const auto& [item, count] : Contents(m_host))
        if (view.CountStack(item) != count)
            return false;
    for (const auto& [id, item] : m_objects)
    {
        const auto* seen = Find(view.objects, id);
        if (!seen || seen->present != item.present || seen->grip != item.grip)
            return false;
    }
    return true;
}
} // namespace Coop
