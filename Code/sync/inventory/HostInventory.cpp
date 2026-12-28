#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Hand.h>
#include <inventory/rules/Objects.h>
#include <inventory/rules/Pickup.h>
#include <utility>

namespace Coop
{
const Taker* HostInventory::FindPlayer(PlayerId aPlayer) const
{
    const auto* row = Find(m_roster.Read(), aPlayer);
    return row ? &row->player : nullptr;
}

const Bag* HostInventory::FindBag(PlayerId aPlayer) const
{
    const auto* row = Find(m_roster.Read(), aPlayer);
    return row ? &row->bag : nullptr;
}

void HostInventory::Join(GameLoop, PlayerId aPlayer, Taker aTaker, Bag aBag, BagSource aSource)
{
    m_order.push_back(aPlayer);
    m_roster.Edit().emplace(aPlayer, PlayerRow{aTaker, std::move(aBag)});
    m_hands.try_emplace(aPlayer);
    if (aSource != BagSource::HostImage)
        WriteSnapshot(aPlayer);
    else
    {
        // Reliable changes since the image have already been queued. Add the latest samples.
        for (const auto& [id, item] : m_objects)
            if (item.grip)
                m_out.SendTo(aPlayer, MessageFrom<NotifyLooseItem>(item));
    }
    if (aSource == BagSource::AlreadyLoaded)
        return;
    for (const auto& [item, count] : Contents(aPlayer))
        m_out.SendTo(aPlayer, MessageFrom<NotifyQuantity>({item, count}));
}

const LooseItem* HostInventory::Object(SubjectId aObject) const
{
    return Find(m_objects, aObject);
}

bool HostInventory::CarryingObject(PlayerId aPlayer) const
{
    const auto* hand = Find(m_hands, aPlayer);
    return hand && hand->holding != SubjectId{};
}

void HostInventory::Moving(SubjectId aId, ActionId aAction)
{
    // A later physical pose replaces the last hand position for files and late viewers.
    if (auto* item = Find(m_objects, aId); item && !item->grip && item->pose.action < aAction)
        ClearPose(*item);
}

void HostInventory::ExpireHands(uint64_t aNow)
{
    for (const auto& [player, hand] : m_hands)
        if (hand.holding != SubjectId{} && aNow > hand.heard && aNow - hand.heard > 2000)
            Drop(player);
}

void HostInventory::Drop(PlayerId aPlayer, bool aReleased)
{
    if (auto* hand = Find(m_hands, aPlayer); hand && hand->holding != SubjectId{})
    {
        auto& item = m_objects.at(hand->holding);
        // While held, a guest's pose is pinned with each save request. Cache the final pose once on release.
        if (HasUnplacedPose(item))
            ++m_dropVersion;
        item.grip.reset();
        // Only an intentional release authorizes the former holder's first free sample.
        if (!aReleased)
            item.pose.action = m_out.NewAction();
        hand->holding = {};
        m_out.Publish(MessageFrom<NotifyLooseItem>(item));
    }
}

void HostInventory::Leave(GameLoop, PlayerId aPlayer)
{
    Drop(aPlayer);
    std::erase(m_order, aPlayer);
    m_reports.erase(aPlayer);
    m_gold.erase(aPlayer);
    m_hands.erase(aPlayer);
    if (FindPlayer(aPlayer))
        m_roster.Edit().erase(aPlayer);
}

void HostInventory::SetPlayer(GameLoop, PlayerId aPlayer, Taker aTaker)
{
    const auto* player = FindPlayer(aPlayer);
    if (!player)
        return;
    if (!Eligible(&aTaker, player->body))
        Drop(aPlayer);
    if (*player != aTaker)
        m_roster.Edit().at(aPlayer).player = aTaker;
}

void HostInventory::PublishRoll(const PlacedRoll& aRoll)
{
    m_out.Publish(MessageFrom<NotifyPlacedRoll>(aRoll));
}

void HostInventory::Place(LooseItem aItem)
{
    if (!CanPlace(aItem))
        return;
    aItem.pose.object = aItem.object;
    if (m_objects.emplace(aItem.object, aItem).second)
    {
        if (aItem.drop && aItem.present)
            ++m_dropVersion;
        m_out.Publish(MessageFrom<NotifyLooseItem>(aItem));
    }
}

int32_t HostInventory::CountStack(PlayerId aPlayer, const StackKey& aItem) const
{
    const auto* bag = FindBag(aPlayer);
    const auto* count = bag ? Find(*bag, aItem) : nullptr;
    return count ? *count : 0;
}

void HostInventory::Transferred(GameLoop, PlayerId aPlayer, const Amount& aAmount, Inventory& aLocal, PlayerId aOther)
{
    // Neither side of a scripted handoff between players has had a native change yet.
    if (aOther != PlayerId{})
        Change(aOther, {aAmount.item, -aAmount.delta});
    if (aAmount.item.HasBinding())
        aPlayer = m_host; // The real list always crosses Skyrim's player, whoever pressed.
    if (aPlayer != m_host)
        return Change(aPlayer, aAmount);

    // 16059 already changed the player's bag. An amount notice would try to apply it again.
    m_roster.Edit().at(aPlayer).bag[aAmount.item] += aAmount.delta;
    aLocal.Transferred(aAmount);
}

void HostInventory::Reward(GameLoop, PlayerId aPlayer, const Amount& aCredit, bool aDress)
{
    if (aCredit.delta)
        Change(aPlayer, aCredit);
    if (aDress)
        m_out.SendTo(aPlayer, MessageFrom<NotifyDress>({aCredit.item.base}));
}

void HostInventory::Change(PlayerId aPlayer, const Amount& aAmount)
{
    m_roster.Edit().at(aPlayer).bag[aAmount.item] += aAmount.delta;
    m_out.SendTo(aPlayer, MessageFrom<NotifyAmount>(aAmount));
}

void HostInventory::OnGrab(PlayerId aSender, const Grab& aGrab, Inventory& aLocal, bool aDragging, uint64_t aNow)
{
    const auto refuse = [&](Reason aReason) {
        m_out.SendTo(aSender, MessageFrom<NotifyUnavailable>({aGrab.object, aReason, aGrab.press}));
    };
    auto* hand = Find(m_hands, aSender);
    const auto* player = FindPlayer(aSender);
    if (!hand || !FreshPress(player, *hand, aGrab))
        return refuse(Reason::Ineligible);
    hand->lastPress = aGrab.press;
    const auto* known = Find(m_objects, aGrab.object);
    if (const auto reason = RefuseGrab(*player, *hand, known, aDragging))
        return refuse(*reason);
    if (PendingPickup(aGrab.object))
        return refuse(Reason::Held);
    auto item = Inspect(aGrab.object, known, aLocal);
    if (!item)
        return refuse(Reason::Gone);
    item->grip = Grip{aSender, m_out.NewAction()};
    item->pose.action = item->grip->action;
    ClearPose(*item);
    hand->holding = aGrab.object;
    hand->heard = aNow;
    m_objects[aGrab.object] = *item;
    m_out.Publish(MessageFrom<NotifyLooseItem>(*item));
}

void HostInventory::OnRelease(PlayerId aSender, const Release& aRelease)
{
    auto* item = Find(m_objects, aRelease.rest.object);
    if (const auto rest = DecideRelease(FindPlayer(aSender), item, aSender, aRelease))
    {
        item->pose = *rest;
        Drop(aSender, true);
    }
}

void HostInventory::OnRequest(GameLoop, PlayerId aSender, const RequestMessage& aMessage, Inventory& aLocal,
                              bool aDragging, uint64_t aNow)
{
    if (const auto* edit = MessageAs<RequestAliasEdit>(aMessage))
        return OnAliasEdit(aSender, *edit);
    if (const auto* report = MessageAs<RequestAmount>(aMessage))
        return OnReport(aSender, *report);
    if (const auto* grab = MessageAs<RequestGrab>(aMessage))
        return OnGrab(aSender, *grab, aLocal, aDragging, aNow);
    if (const auto* grab = MessageAs<RequestScriptGrab>(aMessage))
    {
        if (TellGrab(aSender == m_host, FindPlayer(aSender), Find(m_objects, grab->object), *grab))
            m_grabbed.push_back(grab->object);
        return;
    }
    if (const auto* release = MessageAs<RequestRelease>(aMessage))
        return OnRelease(aSender, *release);
    if (const auto* pose = MessageAs<RequestPose>(aMessage))
    {
        auto* item = Find(m_objects, pose->object);
        if (!AcceptPose(item, aSender, *pose))
            return;
        item->pose = *pose;
        m_hands.at(aSender).heard = aNow;
        m_out.RelayPose(MessageFrom<NotifyPose>(*pose));
    }
}

void HostInventory::WriteSnapshot(PlayerId aRecipient)
{
    for (const auto& [id, item] : m_objects)
        m_out.SendTo(aRecipient, MessageFrom<NotifyLooseItem>(item));
}
} // namespace Coop
