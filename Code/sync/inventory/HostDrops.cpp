#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Drops.h>
#include <inventory/rules/Pickup.h>

namespace Coop
{
void HostInventory::ReserveDrop(PlayerId aPlayer, const Report& aReport, int32_t aAccepted)
{
    const auto stack = ApproveDrop(FindPlayer(aPlayer), aReport, aAccepted);
    if (!stack || !aReport.drop)
    {
        // A crossed debit may have left only part of the stack. Reject the entire move,
        // return the portion debited and have the owner withdraw the original.
        const auto refusal = RejectDrop(aReport, aAccepted);
        if (refusal.refund)
            Change(aPlayer, *refusal.refund);
        m_out.SendTo(aPlayer, MessageFrom<NotifyUnavailable>(refusal.reply));
        return;
    }
    auto id = DropId(m_out.NewAction());
    while (m_objects.contains(id))
        id = DropId(m_out.NewAction());
    m_drops.push_back(
        {id, stack->item, true, {}, {id}, stack->count, DropOrigin{*aReport.drop, aPlayer, aReport.change}});
}

void HostInventory::Spawn(GameLoop, const GroundStack& aStack)
{
    // A console placement has no original on the ground and no corresponding player debit.
    if (!CanSpawnDrop(aStack))
        return;
    auto id = DropId(m_out.NewAction());
    while (m_objects.contains(id))
        id = DropId(m_out.NewAction());
    m_drops.push_back({id, aStack.stack.item, true, {}, {id}, aStack.stack.count, DropOrigin{aStack.site}});
}

void HostInventory::PublishDrops(Inventory& aLocal)
{
    std::erase_if(m_drops, [&](const LooseItem& item) {
        if (!item.drop)
            return true;
        const auto& origin = *item.drop;
        DropRead placed;
        if (InstallHostDrop(item, m_host, FindPlayer(origin.player), CountStack(m_host, item.item)))
            placed = aLocal.InstallDrop(item);
        const auto plan = PublishDrop(item, m_host, placed);
        if (plan.refusal)
            m_out.SendTo(origin.player, MessageFrom<NotifyUnavailable>(*plan.refusal));
        if (!plan.publish)
            return !plan.wait;
        if (plan.debitHost)
        {
            m_roster.Edit().at(m_host).bag[item.item] -= item.count;
            aLocal.Transferred({item.item, -item.count});
        }
        // Even a guest's bound drop moves the host's real list. The loaded ESS may still have it in the bag.
        if (plan.invalidate)
            m_loadedDropsIntact = false;
        if (plan.remember)
            RememberImage(item.object, placed.form);
        Place(item);
        // Only the first notice can match the dropper's original. Rejoins have a different inbox.
        if (auto* placedItem = Find(m_objects, item.object); placedItem && placedItem->drop)
            placedItem->drop = StoredDrop(*placedItem->drop);
        return true;
    });
}

void HostInventory::RememberImage(SubjectId aObject, uint32_t aForm)
{
    m_images[aObject] = aForm;
    // Place publishes new drops. Only a later creation changes an existing record.
    const auto* item = Object(aObject);
    if (item && item->drop && item->drop->image != aForm)
        ++m_dropVersion;
}

void HostInventory::Consume(LooseItem& aItem)
{
    aItem.present = false;
    aItem.grip.reset();
    if (!aItem.drop)
        return;
    // The loaded file still contains that floor reference. A fresh capture must replace it.
    if (ChangesLoadedDrop(aItem))
        m_loadedDropsIntact = false;
    aItem.drop->image = {};
    m_images.erase(aItem.object);
    ++m_dropVersion;
}

bool HostInventory::HasUnplacedPose(const LooseItem& aItem) const
{
    return UnplacedPose(aItem, m_images.contains(aItem.object));
}

void HostInventory::ClearPose(LooseItem& aItem)
{
    if (HasUnplacedPose(aItem))
        ++m_dropVersion;
    aItem.pose.tick = 0;
}

std::optional<Pose> HostInventory::HeldDropPose(GameLoop, PlayerId aPlayer) const
{
    const auto id = m_hands.at(aPlayer).holding;
    if (id == SubjectId{})
        return {};
    const auto& item = m_objects.at(id);
    if (HasUnplacedPose(item))
        return SavedDropPose(item.pose);
    return {};
}

std::optional<LooseItem> HostInventory::Inspect(SubjectId aObject, const LooseItem* apKnown, Inventory& aLocal) const
{
    // A guest can pick its drop up before the host loads the cell. After native placement the
    // same live stack check as a placed pickup is required, including after a script took it.
    const auto step = InspectDropSource(apKnown, m_images.contains(aObject));
    if (step == DropInspection::Wait)
        return {};
    if (step == DropInspection::Record)
        return *apKnown;
    return ResolvePlaced(aObject, apKnown, aLocal.InspectLoose(aObject));
}
} // namespace Coop
