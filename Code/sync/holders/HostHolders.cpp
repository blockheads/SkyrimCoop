#include <Messages/HolderMessages.h>
#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <holders/HostHolders.h>
#include <utility>

namespace Coop
{
namespace
{
struct Progress
{
    int32_t moved{};
    int32_t remaining{};
};

// 16059 consumes one real list at a time. Re-find it after every call and yield to a reader
// without repeating an already applied part. A native refusal ends the press.
Progress MoveLists(HolderPort& aPort, const HolderTarget& aTarget, HolderEdit aEdit, HolderRead& aSeen)
{
    int32_t moved = 0;
    for (int n = 0; n < 32 && aEdit.delta; ++n)
    {
        auto after = aPort.Change(aTarget, aEdit);
        if (!after)
            break;
        const auto amount = ObservedMove(aEdit, aSeen, *after);
        aSeen = std::move(*after);
        if (!amount)
            return {moved};
        moved += amount;
        aEdit.delta += amount;
        const auto* current = Find(aSeen.items, aEdit.item);
        aEdit.before = current ? *current : 0;
        if (aEdit.delta < -aEdit.before || aEdit.delta > INT32_MAX - aEdit.before)
            return {moved};
    }
    return {moved, aEdit.delta < 0 ? -aEdit.delta : aEdit.delta};
}
} // namespace

void HostHolders::Request(GameLoop, PlayerId aSender, const HolderRequest& aRequest)
{
    if (!m_pPort)
        return m_out.SendTo(aSender, MessageFrom<NotifyUnavailable>({aRequest.holder.object, Reason::TransferFailed}));
    auto& last = m_last[aSender];
    if (aRequest.press <= last)
        return m_out.SendTo(
            aSender, MessageFrom<NotifyUnavailable>({aRequest.holder.object, Reason::StaleOffer, aRequest.press}));
    last = aRequest.press;
    m_pending.push_back({aSender, aRequest});
}

void HostHolders::Close(PlayerId aPlayer)
{
    m_shops.erase(aPlayer);
    for (auto& [id, row] : m_watched)
        row.viewers.erase(aPlayer);
}

HostHolders::Watched& HostHolders::Remember(HolderTarget aTarget, HolderRead aRead, PlayerId aReply)
{
    auto& row = m_watched[aTarget.id];
    if (row.target.handle != aRead.handle)
        row.viewers.clear();
    row.target = aTarget;
    row.target.handle = aRead.handle;
    row.refresh = false;
    if (row.contents.revision == ActionId{} || row.contents.items != aRead.items)
    {
        row.contents = {aTarget.id, m_out.NewAction(), std::move(aRead.items)};
        row.changed = true;
    }
    if (auto* menu = Find(row.viewers, aReply))
        menu->answer = true;
    return row;
}

HolderResult HostHolders::Apply(GameLoop, const Taker& aPlayer, const Bag& aBag, const ActorRole* apRole,
                                std::span<const ActorSource> aSources)
{
    auto& [sender, request, credited] = m_pending.front();
    if (request.barter)
        return Barter(aPlayer, aBag, apRole, aSources);
    const auto reject = [&](Reason aReason) {
        m_out.SendTo(sender, MessageFrom<NotifyUnavailable>({request.holder.object, aReason}));
        m_pending.pop_front();
        return HolderResult{};
    };
    if (!request.move && request.actor == aPlayer.body)
    {
        Close(sender);
        if (request.holder == HolderId{})
        {
            m_pending.pop_front();
            return {};
        }
    }
    if (!CanUseHolder(aPlayer, request))
        return reject(Reason::Ineligible);
    const auto* watch = Find(m_watched, request.holder);
    const auto* menu = watch ? Find(watch->viewers, sender) : nullptr;
    auto target = RequestedTarget(request, menu, apRole, aSources);
    if (!target)
        return reject(Reason::Gone);
    auto seen = m_pPort->Read(*target);
    if (!seen)
        return {true};
    if (!seen->handle)
    {
        if (request.move)
            Close(sender);
        return reject(Reason::Gone);
    }
    target->handle = seen->handle;
    if (!request.move)
    {
        auto& row = Remember(*target, std::move(*seen));
        row.viewers[sender] = {request.actor, request.holder, target->handle};
        m_pending.pop_front();
        return {};
    }

    if (auto bound = MatchBoundTake(request, *seen))
    {
        m_pending.pop_front();
        return {.bound = std::move(bound)};
    }
    const auto plan = PlanHolderMove(sender, m_host, *request.move, *seen, aBag);
    if (!plan)
    {
        Remember(*target, std::move(*seen), sender);
        return reject(Reason::Insufficient);
    }

    const auto progress = MoveLists(*m_pPort, *target, plan->edit, *seen);
    if (progress.remaining && !progress.moved)
        return {true};
    if (seen->handle)
        Remember(*target, std::move(*seen), sender);
    if (!progress.moved)
        return reject(Reason::TransferFailed);
    // Credit what already crossed now. Only the unpaid remainder stays ahead of later presses.
    if (progress.remaining)
    {
        credited = true;
        request.move->stack.count = progress.remaining;
    }
    else
        m_pending.pop_front();
    return {progress.remaining != 0, Amount{plan->carried, progress.moved}};
}

bool HostHolders::PayTrainer(GameLoop, const Tuition& aPayment, const ActorRole* apRole,
                             std::span<const ActorSource> aSources)
{
    auto trainer = HostTarget({aPayment.trainer.actor, aPayment.trainer.life}, apRole, aSources);
    if (!trainer)
        return true;
    auto seen = m_pPort->Read(*trainer);
    if (!seen)
        return false;
    const auto& gold = aPayment.gold;
    const auto* held = Find(seen->items, gold);
    const auto count = held ? *held : 0;
    if (!seen->handle || count > INT32_MAX - aPayment.paid)
        return true;
    auto after = m_pPort->Change(*trainer, {gold, count, aPayment.paid});
    if (!after)
        return false;
    if (after->handle)
    {
        Remember(*trainer, std::move(*after));
        for (auto& [player, shop] : m_shops)
            if (shop.merchant.id == trainer->id)
                shop.refresh = true;
    }
    return true;
}

void HostHolders::Refresh(GameLoop, const std::set<uint32_t>& aChanged)
{
    ReturnStock();
    if (m_returns.empty())
        RefreshShops(aChanged);
    else
        for (auto& [player, shop] : m_shops)
            shop.refresh = true;
    for (auto it = m_watched.begin(); it != m_watched.end();)
    {
        const auto current = it++;
        auto& row = current->second;
        if (!row.viewers.empty() && (row.refresh || aChanged.contains(row.target.form)))
        {
            auto seen = m_pPort->Read(row.target);
            row.refresh = !seen;
            if (!seen)
                continue;
            if (!seen->handle)
            {
                m_watched.erase(current);
                continue;
            }
            Remember(row.target, std::move(*seen));
        }
        // Take All may also close the menu in this batch. A change to a body is still visible.
        const bool showBody = row.changed && row.target.id.life != LifeId{};
        if (showBody)
            m_out.Broadcast(MessageFrom<NotifyHolderContents>(row.contents), m_host);
        for (auto& [player, menu] : row.viewers)
        {
            if (!showBody && player != m_host && (row.changed || menu.answer))
                m_out.SendTo(player, MessageFrom<NotifyHolderContents>(row.contents));
            menu.answer = false;
        }
        row.changed = false;
        if (row.viewers.empty())
            m_watched.erase(current);
    }
}

void HostHolders::Leave(GameLoop, PlayerId aPlayer)
{
    Close(aPlayer);
    m_last.erase(aPlayer);
    std::erase_if(m_pending, [aPlayer](const HolderOrder& aOrder) { return aOrder.sender == aPlayer; });
}

void HostHolders::Retire(GameLoop, ActorLife aBody)
{
    m_watched.erase({aBody.actor, aBody.life});
    std::erase_if(m_shops, [=](const auto& aRow) {
        return aRow.second.customer == aBody || aRow.second.merchant.id == HolderId{aBody.actor, aBody.life};
    });
    for (auto& [id, row] : m_watched)
        std::erase_if(row.viewers, [=](const auto& aRow) { return aRow.second.actor == aBody; });
}
} // namespace Coop
