#include <Values/WorldSave.h>
#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Drops.h>
#include <utility>

namespace Coop
{
SavedInventory HostInventory::Snapshot(GameLoop, InventoryImage aImage) const
{
    SavedInventory result;
    for (const auto& [id, item] : m_objects)
    {
        const auto* form = item.drop ? Find(m_images, id) : nullptr;
        if (auto saved = ItemForSave(item, aImage, form ? *form : 0))
            result.objects.push_back(std::move(*saved));
    }
    if (aImage == InventoryImage::Ordinary)
        return result;
    return result;
}

void HostInventory::RestoreDrops(GameLoop, const SavedInventory& aInventory)
{
    for (const auto& item : aInventory.objects)
        if (auto saved = ItemForSave(item, InventoryImage::Ordinary, 0))
            Place(std::move(*saved));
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
