#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <inventory/HostInventory.h>
#include <inventory/Inventory.h>
#include <inventory/rules/Alias.h>
#include <inventory/rules/Pickup.h>
#include <party/rules/Ownership.h>
#include <utility>

namespace Coop
{
std::vector<ItemId> HostInventory::TakeKeys(GameLoop)
{
    return std::exchange(m_keys, {});
}

bool HostInventory::PendingPickup(SubjectId aObject) const
{
    for (const auto& [id, pending] : m_pending)
        if (pending.work.move.list.source == aObject)
            return true;
    return false;
}

std::optional<Quantity> HostInventory::ForSale(GameLoop, SubjectId aObject, Inventory& aLocal) const
{
    const auto* known = Find(m_objects, aObject);
    if (PendingPickup(aObject) || (known && (!known->present || known->grip)) ||
        aLocal.m_port.Observe(aObject).held == aObject)
        return {};
    const auto item = Inspect(aObject, known, aLocal);
    if (!item || item->grip || item->item.HasBinding())
        return {};
    auto stack = item->item;
    stack.owner = {};
    return Quantity{stack, item->count};
}

bool HostInventory::ScriptAnswers(PlayerId aSender, const Take& aTap, const Inventory& aLocal) const
{
    return !RefuseTap(FindPlayer(aSender), Find(m_objects, aTap.object), aTap) && !PendingPickup(aTap.object) &&
           LeftToScript(aSender == m_host, aTap.object, aLocal.m_port.Observe(aTap.object));
}

std::optional<TakeResult> HostInventory::OnTake(GameLoop, PlayerId aSender, const Take& aTap, Inventory& aLocal,
                                                bool aBought)
{
    const auto refuse = [&](const Unavailable& aReply) -> std::optional<TakeResult> {
        // A refused sale is answered by the shop. The buyer never asked for an ordinary pickup to retry.
        if (!aBought)
            m_out.SendTo(aSender, MessageFrom<NotifyUnavailable>(aReply));
        return {};
    };
    const auto* known = Find(m_objects, aTap.object);
    const auto* player = FindPlayer(aSender);
    if (const auto reason = RefuseTap(player, known, aTap))
        return refuse({aTap.object, *reason});

    if (PendingPickup(aTap.object))
        return refuse({aTap.object, Reason::Held});

    // 40533 can reach us before registration. Only the host resolves the reference and its count.
    auto item = Inspect(aTap.object, known, aLocal);
    if (!item)
        return refuse({aTap.object, Reason::Gone});
    if (aBought)
        item->item.owner = {};
    auto result = DecideTake(aSender, player, &*item, aTap, CountStack(aSender, item->item));
    if (const auto* refusal = std::get_if<Unavailable>(&result))
        return refuse(*refusal);

    auto& taken = std::get<Taken>(result);
    taken.bought = aBought;
    // Bindings take precedence over keys. Resolve their names only after the native move commits.
    auto form = item->item.HasBinding() ? ItemInfo{} : aLocal.m_port.DescribeItem(item->item.base, ItemNames::Keys);
    const auto grant = ClassifyGrant({item->item, form.key});
    if (grant == Grant::Shared)
    {
        const auto* host = FindPlayer(m_host);
        if (!host)
            return refuse({aTap.object, Reason::Ineligible});
        const auto list = PlacedAlias(aTap.object, item->item);
        if (m_pending.contains(list.stack))
            return refuse({aTap.object, Reason::Held});
        m_objects[aTap.object] = *item;
        const AliasMove move{m_out.NewAction(), aSender, aTap.actor, list, host->body, taken.stack};
        m_pending.emplace(list.stack, Transfer{{move, AliasOperation::Move}});
        return {};
    }
    if (taken.released)
        m_hands.at(taken.released->writer).holding = {};
    Consume(*item);
    m_objects[aTap.object] = *item;
    m_roster.Edit().at(aSender).bag[taken.stack.item] += taken.stack.count;
    m_out.Publish(MessageFrom<NotifyTaken>(taken));
    if (grant != Grant::MissingKey)
        return TakeResult{std::move(taken), {}};
    m_keys.push_back(taken.stack.item.base);
    return TakeResult{std::move(taken), std::move(form.name)};
}
} // namespace Coop
