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

std::optional<TakeResult> HostInventory::OnTake(GameLoop, PlayerId aSender, const Take& aTap, Inventory& aLocal)
{
    const auto refuse = [&](const Unavailable& aReply) -> std::optional<TakeResult> {
        m_out.SendTo(aSender, MessageFrom<NotifyUnavailable>(aReply));
        return {};
    };
    const auto* known = Find(m_objects, aTap.object);
    const auto* player = FindPlayer(aSender);
    if (const auto reason = BeginTake(player, known, aTap, PendingPickup(aTap.object)))
        return refuse({aTap.object, *reason});

    // 40533 can reach us before registration. Only the host resolves the reference and its count.
    auto item = Inspect(aTap.object, known, aLocal);
    auto result =
        DecideTake(aSender, player, item ? &*item : nullptr, aTap, item ? CountStack(aSender, item->item) : 0);
    if (const auto* refusal = std::get_if<Unavailable>(&result))
        return refuse(*refusal);

    if (!item)
        return {};
    auto& taken = std::get<Taken>(result);
    // Bindings take precedence over keys. Resolve their names only after the native move commits.
    auto form = ReadKeyName(item->item) ? aLocal.m_port.DescribeItem(item->item.base, ItemNames::Keys) : ItemInfo{};
    const auto grant = ClassifyGrant({item->item, form.key});
    if (grant == Grant::Shared)
    {
        const auto* host = FindPlayer(m_host);
        const auto list = PlacedAlias(aTap.object, item->item);
        if (const auto reason = RefuseBinding(host, m_pending.contains(list.stack)))
            return refuse({aTap.object, *reason});
        if (!host)
            return {};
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
