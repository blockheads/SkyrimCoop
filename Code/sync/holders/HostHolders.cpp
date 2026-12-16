#include <Messages/HolderMessages.h>
#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <holders/HostHolders.h>
#include <holders/rules/Barter.h>
#include <iterator>
#include <party/rules/Payment.h>
#include <utility>

namespace Coop
{
namespace
{
// 16059 consumes one real list at a time. Re-find it after every call.
TransferProgress MoveLists(HolderPort& aPort, const HolderTarget& aTarget, HolderEdit aEdit, HolderRead& aSeen)
{
    TransferProgress progress;
    unsigned writes = 0;
    do
    {
        auto after = aPort.Change(aTarget, aEdit);
        progress = NextList(progress, aEdit, aSeen, after, ++writes);
        if (after)
            aSeen = std::move(*after);
        aEdit.before = progress.before;
        aEdit.delta = progress.delta;
    } while (progress.again);
    return progress;
}
} // namespace

void HostHolders::Request(GameLoop, PlayerId aSender, const HolderRequest& aRequest)
{
    const auto* last = Find(m_last, aSender);
    if (const auto refusal = RejectPress(m_pPort != nullptr, last ? *last : 0, aRequest))
        return m_out.SendTo(aSender, MessageFrom<NotifyUnavailable>(*refusal));
    m_last[aSender] = aRequest.press;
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
    const auto revision = UpdateHolder(row.target, row.contents, aRead);
    if (revision.clearViewers)
        row.viewers.clear();
    row.target = aTarget;
    row.target.handle = aRead.handle;
    row.refresh = false;
    if (revision.publish)
    {
        row.contents = {aTarget.id, m_out.NewAction(), std::move(aRead.items)};
        row.changed = true;
    }
    if (auto* menu = Find(row.viewers, aReply))
        menu->resend = true;
    return row;
}

HolderResult HostHolders::MoveBinding(PlayerId aSender, const HolderTarget& aTarget, const HolderMove& aMove,
                                      ItemId aOwner, const std::optional<GiftOffer>& aOffer)
{
    const auto edit = BindingEdit(aMove, aOffer);
    auto after = m_pPort->Change(aTarget, edit);
    if (!after)
        return {true};
    const auto amount = MovedBinding(edit, aTarget.handle, *after);
    const auto unit = after->giftUnit;
    if (after->handle)
        Remember(aTarget, std::move(*after));
    if (!amount)
        return {};
    m_out.Publish(MessageFrom<NotifyHolderBinding>({aTarget.id, aMove}));
    m_out.Broadcast(MessageFrom<NotifyAliasMoved>({m_out.NewAction(), edit.item.alias, aSender}));
    HolderResult result{.amount = amount, .source = aTarget, .owner = aOwner, .action = aMove.action};
    if (aOffer)
        result.selection = GiftProgress{aOffer->ticket, AddGiftValue(0, unit, amount->delta)};
    return result;
}

bool HostHolders::ServeChestDuringGift(const GiftOffer& aOffer)
{
    for (auto it = m_pending.begin(); it != m_pending.end(); ++it)
    {
        const auto* request = std::get_if<HolderRequest>(&it->request);
        switch (DuringGift(m_host, aOffer, it->sender, request, it->credited))
        {
        case GiftQueueStep::Stop:
            return false;
        case GiftQueueStep::SkipSelection:
            continue;
        case GiftQueueStep::ServeChest:
            // The next pass reads the guest's own player, role and bag. Leave all gift presses in order.
            std::rotate(m_pending.begin(), it, std::next(it));
            return true;
        }
    }
    return false;
}

HolderResult HostHolders::Apply(GameLoop, const Taker& aPlayer, const Bag& aBag, const ActorRole* apRole,
                                std::span<const ActorSource> aSources, const Bag* apOther, uint64_t aNow,
                                const CreatedContainers& aCreated, const std::optional<GiftOffer>& aOffer)
{
    auto& [sender, pending, credited] = m_pending.front();
    if (const auto* debit = std::get_if<ScriptDebit>(&pending))
    {
        HolderResult result{.debit = *debit};
        m_pending.pop_front();
        return result;
    }
    if (auto* move = std::get_if<ScriptMove>(&pending))
        return ApplyScript(*move, aPlayer, aBag, apRole, aSources, apOther, aNow);
    auto& request = std::get<HolderRequest>(pending);
    const auto reject = [&](Reason aReason) {
        m_out.SendTo(sender, MessageFrom<NotifyUnavailable>({request.holder.object, aReason}));
        m_pending.pop_front();
        return HolderResult{};
    };
    const auto order = BeginOrder(aPlayer, request, aOffer);
    if (order.close)
        Close(sender);
    switch (order.step)
    {
    case HolderOrderStep::Stale:
        return reject(Reason::StaleOffer);
    case HolderOrderStep::GiftClose: {
        const auto ticket = request.gift;
        m_pending.pop_front();
        return {.selection = GiftProgress{ticket, 0, true}};
    }
    case HolderOrderStep::Barter:
        return Barter(aPlayer, aBag, apRole, aSources);
    case HolderOrderStep::Close:
        m_pending.pop_front();
        return {};
    case HolderOrderStep::Reject:
        return reject(Reason::Ineligible);
    case HolderOrderStep::Open:
    case HolderOrderStep::Move:
        break;
    }
    const auto* watch = Find(m_watched, request.holder);
    const auto* menu = watch ? Find(watch->viewers, sender) : nullptr;
    const auto created = aCreated.Resolve(request.holder);
    auto target = RequestedTarget(request, menu, apRole, aSources, created ? &*created : nullptr);
    if (!target)
        return reject(Reason::Gone);
    auto seen = StartHolder(request, *target) == ListRead::Prepare ? m_pPort->PrepareHolder(*target)
                                                                  : m_pPort->Read(*target);
    const auto read = CheckHolder(request, seen, aBag, BorrowsGift(aOffer, sender, m_host) && m_pPort->GiftOpen());
    if (read == ListRead::Wait || !seen)
        return {true};
    if (read == ListRead::Lost)
    {
        if (order.step == HolderOrderStep::Move)
            Close(sender);
        return reject(Reason::Gone);
    }
    target->handle = seen->handle;
    if (read == ListRead::Open)
    {
        auto& row = Remember(*target, std::move(*seen));
        row.viewers[sender] = {request.actor, request.holder, target->handle, request.press};
        m_pending.pop_front();
        return {};
    }
    if (read == ListRead::Gift && aOffer)
        return {.waiting = !ServeChestDuringGift(*aOffer)};
    if (read == ListRead::Insufficient || !request.move)
        return reject(Reason::Insufficient);
    if (read == ListRead::Binding)
    {
        auto result = MoveBinding(sender, *target, *request.move, seen->owner, aOffer);
        if (result.waiting)
            return result;
        if (!result.amount)
            return reject(Reason::TransferFailed);
        m_pending.pop_front();
        return result;
    }
    const auto plan = PlanHolderMove(sender, m_host, *request.move, *seen, aBag, aOffer);
    if (!plan)
    {
        Remember(*target, std::move(*seen), sender);
        return reject(Reason::Insufficient);
    }

    const auto action = request.move->action;
    const auto owner = seen->owner;
    const auto progress = MoveLists(*m_pPort, *target, plan->edit, *seen);
    const auto credit = HolderCreditStep(progress);
    if (credit == TransferCredit::Wait)
        return {true};
    if (seen->handle)
        Remember(*target, std::move(*seen), sender);
    if (credit == TransferCredit::Refuse)
        return reject(Reason::TransferFailed);
    // Credit what already crossed now. Only the unpaid remainder stays ahead of later presses.
    if (credit == TransferCredit::Partial)
    {
        credited = true;
        request.move->stack.count = progress.remaining;
    }
    else
        m_pending.pop_front();
    HolderResult result{.waiting = credit == TransferCredit::Partial,
                        .amount = Amount{plan->carried, progress.moved},
                        .source = target,
                        .owner = owner,
                        .action = action};
    if (aOffer)
        result.selection = GiftProgress{aOffer->ticket, progress.value};
    return result;
}

std::optional<int32_t> HostHolders::Deposit(GameLoop, const HolderTarget& aTarget, StackKey aItem, int32_t aCount)
{
    if (!CanDeposit(m_pPort != nullptr, aCount) || !m_pPort)
        return 0;
    auto before = m_pPort->PrepareHolder(aTarget);
    if (!before)
        return {};
    const auto edit = PlanDeposit(*before, std::move(aItem), aCount);
    if (!edit)
        return 0;
    auto after = m_pPort->Change(aTarget, *edit);
    if (!after)
        return {};
    const auto moved = -ObservedMove(*edit, *before, *after);
    if (after->handle)
        Remember(aTarget, std::move(*after));
    return moved;
}

bool HostHolders::PayTrainer(GameLoop, const Tuition& aPayment, const ActorRole* apRole,
                             std::span<const ActorSource> aSources)
{
    const auto start = StartFee(m_returns.size(), m_pPort != nullptr, apRole, aPayment);
    if (start == FeeStep::Wait)
        return false;
    if (start == FeeStep::Finish || !m_pPort)
    {
        m_fee = {};
        return true;
    }
    const auto trainer = HostTarget({aPayment.trainer.actor, aPayment.trainer.life}, apRole, aSources);
    const auto seen = trainer ? m_pPort->Read(*trainer) : std::nullopt;
    auto plan = PlanFee(aPayment, m_fee, trainer, seen);
    if (plan.step == FeeStep::Pay && trainer && plan.edit)
    {
        auto after = m_pPort->Change(*trainer, *plan.edit);
        plan = FinishFee(aPayment, m_fee, trainer->handle, after);
        if (plan.refresh && after)
        {
            Remember(*trainer, std::move(*after));
            for (auto& [player, shop] : m_shops)
                if (shop.merchant.id == trainer->id)
                    shop.refresh = true;
        }
    }
    if (plan.step == FeeStep::Exhausted)
        m_pPort->Exhausted(ProviderWork::TrainingDeposit, aPayment.trainer.actor);
    m_fee = plan.next;
    return plan.step != FeeStep::Wait;
}

void HostHolders::Created(GameLoop, ObjectId aId, std::optional<ObjectAddress> aHere, bool aAfterRest)
{
    if (!m_pPort)
        return;
    if (const auto target = CreatedTarget(aId, aHere))
    {
        auto& row = m_watched[target->id];
        row.target = *target;
        row.refresh = true;
        if (aAfterRest)
            row.afterRest = true;
        else
            row.initialRoll = true;
    }
    else
        m_watched.erase({SubjectId{aId.form}, {}, aId.birth});
}

void HostHolders::Refresh(GameLoop, const std::set<uint32_t>& aChanged)
{
    ReturnStock();
    if (NextHolder(m_pending.size(), m_returns.size()) == HolderQueue::ReturnStock)
    {
        // No observer should see a temporary short till. Preserve changes during the reader wait.
        for (auto& [player, shop] : m_shops)
            shop.refresh = true;
        for (auto& [id, row] : m_watched)
            row.refresh = row.refresh || aChanged.contains(row.target.form);
        return;
    }
    RefreshShops(aChanged);
    for (auto it = m_watched.begin(); it != m_watched.end();)
    {
        const auto current = it++;
        auto& row = current->second;
        const auto refresh = HolderRefresh(row.initialRoll, row.afterRest, !row.viewers.empty(),
                                           row.refresh, aChanged.contains(row.target.form));
        if (refresh != RefreshStep::Publish)
        {
            auto seen = refresh == RefreshStep::Prepare ? m_pPort->PrepareHolder(row.target)
                                                       : m_pPort->Read(row.target);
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
        const auto audience = HolderAudience(row.initialRoll, row.afterRest, row.changed, row.target.id);
        if (audience == ListAudience::All)
            m_out.Publish(MessageFrom<NotifyHolderContents>(row.contents));
        else if (audience == ListAudience::Body)
            m_out.Broadcast(MessageFrom<NotifyHolderContents>(row.contents), m_host);
        for (auto& [player, menu] : row.viewers)
        {
            const auto reply = ReplyToViewer(m_host, player, menu, audience, row.changed);
            if (reply.contents)
                m_out.SendTo(player, MessageFrom<NotifyHolderContents>(row.contents));
            if (reply.opened)
                m_out.SendTo(player, MessageFrom<NotifyHolderOpened>({menu.opening, row.contents.revision}));
            menu.opening = 0;
            menu.resend = false;
        }
        row.changed = false;
        row.initialRoll = row.afterRest = false;
        if (row.viewers.empty())
            m_watched.erase(current);
    }
}

void HostHolders::InterruptMenus(GameLoop)
{
    // Committed items stay put. Keep script work and any pending returns to the vendor.
    m_shops.clear();
    for (auto& [id, row] : m_watched)
        row.viewers.clear();
    std::erase_if(m_pending, CancelMenuOrder);
}

void HostHolders::Leave(GameLoop, PlayerId aPlayer)
{
    Close(aPlayer);
    m_last.erase(aPlayer);
    std::erase_if(m_pending, [aPlayer](const HolderOrder& aOrder) { return aOrder.sender == aPlayer; });
}

void HostHolders::Retire(GameLoop, ActorLife aBody)
{
    const HolderId gone{aBody.actor, aBody.life};
    m_watched.erase(gone);
    // Reusing a form or handle for a new life cannot revive the old one's inventory.
    std::erase_if(m_returns, [&](const Return& aReturn) { return aReturn.target.id == gone; });
    std::erase_if(m_shops,
                  [=](const auto& aRow) { return RetireShop(aRow.second, aBody); });
    for (auto& [id, row] : m_watched)
        std::erase_if(row.viewers, [=](const auto& aRow) { return aRow.second.actor == aBody; });
}
} // namespace Coop
