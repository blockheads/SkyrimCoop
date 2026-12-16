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
    const auto* host = Find(m_roster.Read(), m_host);
    return InventoryAccounted(last ? *last : 0, aLocal.m_change, m_pending.size(), m_payments.size(),
                              m_drops.size(), host ? &host->bag : nullptr, m_objects, aLocal.m_view);
}
} // namespace Coop
