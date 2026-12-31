#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Drops.h>
#include <inventory/rules/Pickup.h>

namespace Coop
{
SubjectId HostInventory::NewDrop()
{
    auto id = DropId(m_out.NewAction());
    while (m_objects.contains(id))
        id = DropId(m_out.NewAction());
    return id;
}

void HostInventory::ReserveDrop(PlayerId aPlayer, const Report& aReport, int32_t aAccepted)
{
    const auto stack = ApproveDrop(FindPlayer(aPlayer), aReport, aAccepted);
    if (!stack || !aReport.drop)
    {
        // A crossed debit may have left only part of the stack. Reject the entire move,
        // return the portion debited and have the owner withdraw the original.
        if (aAccepted < 0 && !aReport.amount.item.HasBinding())
            Change(aPlayer, {aReport.amount.item, -aAccepted});
        m_out.SendTo(aPlayer, MessageFrom<NotifyUnavailable>({{}, Reason::Insufficient, 0, {}, aReport.change}));
        return;
    }
    const auto id = NewDrop();
    m_drops.push_back(
        {id, stack->item, true, {}, {id}, stack->count, DropOrigin{*aReport.drop, aPlayer, aReport.change}});
}

void HostInventory::Spawn(GameLoop, const GroundStack& aStack)
{
    // A console placement has no original on the ground and no corresponding player debit.
    if (!aStack.site.WellFormed() || !aStack.stack.item.WellFormed() || aStack.stack.count <= 0 ||
        aStack.stack.count > INT16_MAX)
        return;
    const auto id = NewDrop();
    m_drops.push_back({id, aStack.stack.item, true, {}, {id}, aStack.stack.count, DropOrigin{aStack.site}});
}

void HostInventory::PublishDrops(Inventory& aLocal)
{
    std::erase_if(m_drops, [&](const LooseItem& item) {
        if (!item.drop)
            return true;
        const auto& origin = *item.drop;
        const bool fromHostBag = item.item.HasBinding() && origin.player != m_host;
        DropRead placed;
        if (!fromHostBag || (FindPlayer(origin.player) && CountStack(m_host, item.item) == item.count))
            placed = aLocal.InstallDrop(item);
        // A bound list may wait for readers. It cannot be announced until it is really on the floor.
        if (item.item.HasBinding() && placed.state == DropState::Unloaded)
            return false;
        if (placed.state == DropState::Failed)
        {
            // The owner reclaims a refused binding. An ordinary drop remains private.
            if (origin.player != PlayerId{})
                m_out.SendTo(origin.player,
                             MessageFrom<NotifyUnavailable>({{}, Reason::TransferFailed, 0, {}, origin.change}));
            return true;
        }
        if (fromHostBag)
        {
            m_roster.Edit().at(m_host).bag[item.item] -= item.count;
            aLocal.Transferred({item.item, -item.count});
        }
        // Even a guest's bound drop moves the host's real list. The loaded ESS may still have it in the bag.
        if (item.item.HasBinding())
            m_loadedDropsIntact = false;
        if (placed.state == DropState::Bound)
            RememberImage(item.object, placed.form);
        Place(item);
        // Only the first notice can match the dropper's original. Rejoins have a different inbox.
        if (auto* placedItem = Find(m_objects, item.object); placedItem && placedItem->drop)
        {
            placedItem->drop->player = {};
            placedItem->drop->change = {};
        }
        return true;
    });
}

void HostInventory::Retire(LooseItem& aItem)
{
    if (aItem.grip)
        if (auto* hand = Find(m_hands, aItem.grip->writer); hand && hand->holding == aItem.object)
            hand->holding = {};
    Consume(aItem);
    m_out.Publish(MessageFrom<NotifyLooseItem>(aItem));
}

void HostInventory::Deleted(const LooseItem& aItem)
{
    auto* known = Find(m_objects, aItem.object);
    if (!LeavesWorld(known, PendingPickup(aItem.object)))
        return;
    if (known)
    {
        known->item = aItem.item; // A script moved its list, quest binding included: the bare reference is gone.
        Retire(*known);
    }
    else
        Place(aItem);
}

void HostInventory::RetireMissingDrops(Inventory& aLocal)
{
    std::vector<SubjectId> gone;
    for (const auto& [id, _] : m_images)
    {
        const auto* item = Find(m_objects, id);
        if (item && DropGone(*item, aLocal.m_port.Observe(id).removed, PendingPickup(id)))
            gone.push_back(id);
    }
    for (const auto id : gone)
        if (auto* item = Find(m_objects, id))
            Retire(*item);
}

void HostInventory::RememberImage(SubjectId aObject, uint32_t aForm)
{
    if (aForm)
    {
        std::vector<SubjectId> reused;
        for (const auto& [id, item] : m_objects)
        {
            const auto* bound = Find(m_images, id);
            if (ReusedDropImage(id, item, bound ? *bound : 0, aObject, aForm))
                reused.push_back(id);
        }
        for (const auto id : reused)
        {
            auto& old = m_objects.at(id);
            if (PendingPickup(id))
                ForgetImage(old);
            else
                Retire(old);
        }
    }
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
    if (aItem.drop)
        ForgetImage(aItem);
}

void HostInventory::ForgetImage(LooseItem& aItem)
{
    // The loaded file still contains that floor reference. A fresh capture must replace it.
    if (aItem.drop && std::exchange(aItem.drop->image, {}))
        m_loadedDropsIntact = false;
    m_images.erase(aItem.object);
    ++m_dropVersion;
}

bool HostInventory::HasUnplacedPose(const LooseItem& aItem) const
{
    return aItem.pose.tick && aItem.present && aItem.drop && !aItem.drop->image && !m_images.contains(aItem.object);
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
    if (apKnown && apKnown->drop && !m_images.contains(aObject))
    {
        if (apKnown->drop->image)
            return {}; // The saved reference must bind before a pickup can consume it.
        return *apKnown;
    }
    return ResolvePlaced(aObject, apKnown, aLocal.InspectLoose(aObject));
}
} // namespace Coop
