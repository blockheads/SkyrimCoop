#include <Messages/HolderMessages.h>
#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <cstdlib>
#include <holders/HostHolders.h>
#include <holders/rules/Barter.h>
#include <iterator>
#include <party/rules/Payment.h>
#include <utility>

namespace Coop
{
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
        menu->resend = true;
    // Take All can close the menu before this result goes out: its player still gets it.
    if (aReply != PlayerId{} && aReply != m_host)
        row.takers.insert(aReply);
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
                                const CreatedContainers& aCreated, const std::optional<GiftOffer>& aOffer,
                                const ShopFloor& aFloor)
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
    if (!MatchesGift(request, aOffer))
        return reject(Reason::StaleOffer);
    if (aOffer && !request.move)
    {
        m_pending.pop_front();
        return {.selection = GiftProgress{aOffer->ticket, 0, true}};
    }
    if (request.barter)
        return Barter(aPlayer, aBag, apRole, aSources, aFloor);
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
    const auto created = aCreated.Resolve(request.holder);
    auto target = RequestedTarget(request, menu, apRole, aSources, created ? &*created : nullptr);
    if (!target)
        return reject(Reason::Gone);
    auto seen = !request.move && target->id.life == LifeId{} ? m_pPort->PrepareHolder(*target)
                                                               : m_pPort->Read(*target);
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
        row.viewers[sender] = {request.actor, request.holder, target->handle, request.press};
        m_pending.pop_front();
        return {};
    }

    // The UI owns both lists until Hide. This also covers a gift that needs a bound list.
    if (aOffer && sender == m_host && m_pPort->GiftOpen())
        return {.waiting = !ServeChestDuringGift(*aOffer)};

    if (request.move->stack.item.HasBinding())
    {
        if (!CanMoveBinding(*request.move, *seen, aBag))
            return reject(Reason::Insufficient);
        auto result = MoveBinding(sender, *target, *request.move, seen->owner, aOffer);
        if (result.waiting)
            return result;
        if (!result.amount)
            return reject(Reason::TransferFailed);
        m_pending.pop_front();
        return result;
    }
    auto plan = PlanHolderMove(sender, m_host, *request.move, *seen, aBag, aOffer);
    if (!plan)
    {
        Remember(*target, std::move(*seen), sender);
        return reject(Reason::Insufficient);
    }

    const auto action = request.move->action;
    const auto owner = seen->owner;
    // 16059 consumes one real list at a time. Re-find it after every call and yield to a reader
    // without repeating an already applied part. A native refusal ends the press.
    auto& transfer = *plan;
    while (transfer.step == TransferStep::Change)
    {
        auto after = m_pPort->Change(*target, transfer.edit);
        transfer = AdvanceTransfer(std::move(transfer), *seen, after);
        if (after)
            *seen = std::move(*after);
    }
    if (transfer.step == TransferStep::Wait)
        return {true};
    if (seen->handle)
        Remember(*target, std::move(*seen), sender);
    if (transfer.step == TransferStep::Refuse)
        return reject(Reason::TransferFailed);
    // Credit what already crossed now. Only the unpaid remainder stays ahead of later presses.
    const bool partial = transfer.step == TransferStep::Partial;
    if (partial)
    {
        credited = true;
        request.move->stack.count = std::abs(transfer.edit.delta);
    }
    else
        m_pending.pop_front();
    HolderResult result{.waiting = partial,
                        .amount = Amount{std::move(transfer.carried), transfer.moved},
                        .source = target,
                        .owner = owner,
                        .action = action};
    if (aOffer)
        result.selection = GiftProgress{aOffer->ticket, transfer.giftValue};
    return result;
}

std::optional<int32_t> HostHolders::Deposit(GameLoop, const HolderTarget& aTarget, StackKey aItem, int32_t aCount)
{
    if (!m_pPort || aCount <= 0)
        return 0;
    auto before = m_pPort->PrepareHolder(aTarget);
    if (!before)
        return {};
    aItem.worn = aItem.wornLeft = false;
    const auto* current = Find(before->items, aItem);
    const auto held = current ? *current : 0;
    if (!before->handle || held < 0 || held > INT32_MAX - aCount)
        return 0;
    const HolderEdit edit{std::move(aItem), held, aCount};
    auto after = m_pPort->Change(aTarget, edit);
    if (!after)
        return {};
    const auto moved = -ObservedMove(edit, *before, *after);
    if (after->handle)
        Remember(aTarget, std::move(*after));
    return moved;
}

bool HostHolders::PayTrainer(GameLoop, const Tuition& aPayment, const ActorRole* apRole,
                             std::span<const ActorSource> aSources)
{
    // Do not change the very purse a refused sale is still restoring.
    if (!m_returns.empty())
        return false;
    const auto finish = [&] {
        m_fee = {};
        return true;
    };
    const auto missing = [&] {
        if (++m_fee.missing < kProviderAttempts)
            return false;
        m_pPort->Exhausted(ProviderWork::TrainingDeposit, aPayment.trainer.actor);
        return finish();
    };
    if (!m_pPort || !apRole || apRole->player || apRole->body != aPayment.trainer)
        return finish();
    const auto trainer = HostTarget({aPayment.trainer.actor, aPayment.trainer.life}, apRole, aSources);
    if (!trainer)
        return missing();
    const auto seen = m_pPort->Read(*trainer);
    if (!seen)
        return false;
    if (seen->handle != trainer->handle)
        return missing();
    const auto* held = Find(seen->items, aPayment.gold);
    const auto count = held ? *held : 0;
    const auto left = aPayment.paid - m_fee.submitted;
    if (count > INT32_MAX - left)
        return finish();
    auto after = m_pPort->Change(*trainer, {aPayment.gold, count, left});
    if (!after)
        return false;
    if (after->handle != trainer->handle)
        return after->attempted ? finish() : missing();
    // An immediate script spend is not permission to credit the same gold again.
    const auto submitted = after->attempted;
    Remember(*trainer, std::move(*after));
    for (auto& [player, shop] : m_shops)
        if (shop.merchant.id == trainer->id)
            shop.refresh = true;
    if (submitted <= 0 || submitted >= left)
        return finish();
    m_fee.submitted += submitted;
    return false;
}

void HostHolders::Rolled(GameLoop, uint32_t aForm)
{
    if (!m_pPort || !aForm || aForm >= 0xff000000)
        return;
    const HolderId id{SubjectId{aForm}};
    auto& row = m_watched[id];
    if (row.target.id != id)
        row.target = {id, aForm};
    row.refresh = true;
    row.initialRoll = row.placedRoll = true;
}

void HostHolders::Join(GameLoop aLoop)
{
    if (!m_pPort)
        return;
    for (const auto form : m_pPort->LoadRolls())
        Rolled(aLoop, form);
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
    if (!m_returns.empty())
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
        const bool publish = row.initialRoll || row.afterRest;
        if ((publish || !row.viewers.empty() || !row.takers.empty()) &&
            (row.refresh || aChanged.contains(row.target.form)))
        {
            auto seen = row.initialRoll ? m_pPort->PrepareHolder(row.target) : m_pPort->Read(row.target);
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
        if (publish && row.placedRoll)
            m_out.Publish(MessageFrom<NotifyHolderRoll>(row.contents));
        else if (publish)
            m_out.Publish(MessageFrom<NotifyHolderContents>(row.contents));
        else if (showBody)
            m_out.Broadcast(MessageFrom<NotifyHolderContents>(row.contents), m_host);
        const bool told = showBody || publish;
        for (auto& [player, menu] : row.viewers)
        {
            const bool asked = menu.opening || menu.resend;
            if (player != m_host && !told && (row.takers.contains(player) || row.changed || asked))
                m_out.SendTo(player, MessageFrom<NotifyHolderContents>(row.contents));
            if (player != m_host && menu.opening)
                m_out.SendTo(player, MessageFrom<NotifyHolderOpened>({menu.opening, row.contents.revision}));
            menu.opening = 0;
            menu.resend = false;
        }
        for (const auto player : row.takers)
            if (!told && !row.viewers.contains(player))
                m_out.SendTo(player, MessageFrom<NotifyHolderContents>(row.contents));
        row.takers.clear();
        row.changed = false;
        row.initialRoll = row.placedRoll = row.afterRest = false;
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
    std::erase_if(m_pending, [](const auto& order) { return std::holds_alternative<HolderRequest>(order.request); });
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
                  [=](const auto& aRow) { return aRow.second.customer == aBody || aRow.second.merchant.id == gone; });
    for (auto& [id, row] : m_watched)
        std::erase_if(row.viewers, [=](const auto& aRow) { return aRow.second.actor == aBody; });
}
} // namespace Coop
