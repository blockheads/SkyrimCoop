#include <game/Game.h>
#include <holders/rules/Transfer.h>
#include <scripts/rules/Orders.h>
#include <utility>

namespace Coop
{
bool Game::Host::OnTake(PlayerId aSender, const Take& aTap, Inventory& aLocal, bool aBought)
{
    if (!aBought && inventory.ScriptAnswers(aSender, aTap, aLocal))
    {
        objects.PressItem(loop, aSender, Facts(aTap.actor.actor), static_cast<uint32_t>(aTap.object),
                          static_cast<uint32_t>(aTap.seen.item.base));
        return false;
    }
    const auto result = inventory.OnTake(loop, aSender, aTap, aLocal, aBought);
    if (!result)
        return false;
    const auto& taken = result->taken;
    if (result->keyName)
        tools.PartyItem(loop, taken.stack.item, *result->keyName, taken.winner);
    crime.TakenBy(loop, taken, aTap.actor);
    return true;
}

void Game::Trained(const Lesson& aLesson)
{
    auto& live = *m_live;
    if (!m_ports.holders || !live.session.AcceptingInput() || aLesson.paid <= 0)
        return;
    const auto target = ResolveMenuHolder(aLesson.trainer, live.copies.View(loop), live.copies.Sources(loop));
    if (target && target->id.life != LifeId{})
        live.inventory.Trained({target->id.object, target->id.life}, aLesson.paid);
    else
        live.inventory.StackChanged(kGold);
}

void Game::TransferItems()
{
    auto& live = *m_live;
    const auto sources = live.copies.Sources(loop);
    const CreatedContainers created{
        [&live](uint32_t form) { return live.host ? live.host->objects.Id(form) : live.objects.Shared(form); },
        [&live](ObjectId id) { return live.host ? live.host->objects.CreatedChest(id) : live.objects.ReplicaOf(id); }};
    if (live.host)
    {
        auto& host = *live.host;
        while (const auto* bill = host.inventory.NextPayment(loop))
        {
            if (!host.holders.PayTrainer(loop, *bill, host.actors.Role(bill->trainer.actor), sources))
                break;
            host.inventory.Paid(loop);
        }
        while (const auto* order = host.holders.Next(loop))
        {
            // Apply can remove the order. Keep the original sender and credit through settlement,
            // even if Skyrim calls Leave from inside the transfer.
            const auto player = order->sender;
            const bool credited = order->credited;
            m_leaveAfterTransfer.emplace();
            const auto* role = host.actors.Role(order->Target());
            const auto* other = role && role->player && host.inventory.FindPlayer(role->owner)
                                    ? &host.inventory.Contents(role->owner)
                                    : nullptr;
            const auto offer = order->GiftRequest() ? live.scripts.GiftFor(loop, player) : std::nullopt;
            const ShopFloor floor{
                [&](SubjectId aId) { return host.inventory.ForSale(loop, aId, live.inventory); },
                [&](SubjectId aId, const Quantity& aStack) {
                    return host.OnTake(player, {aId, host.inventory.Player(player).body, aStack}, live.inventory, true);
                }};
            const auto result = host.holders.Apply(loop, host.inventory.Player(player), host.inventory.Contents(player),
                                                   role, sources, other, m_now, created, offer, floor);
            RecordTransfer(host, player, credited, result);
            if (const auto leaving = std::exchange(m_leaveAfterTransfer, {}))
                for (const auto id : *leaving)
                    Leave(id);
            if (result.waiting)
                break;
        }
    }
    const auto& view = live.copies.View(loop);
    const auto changed =
        live.holders.BetweenFrames(loop, view, sources, live.host ? &live.host->holders : nullptr, created, m_now);
    live.inventory.StackChanged(changed);
}

void Game::RecordTransfer(Host& aHost, PlayerId aPlayer, bool aCredited, const HolderResult& aResult)
{
    if (!aResult.refusal.empty())
        aHost.tools.Refuse(loop, aPlayer, aResult.refusal);
    else if (const auto& debit = aResult.debit)
    {
        const ScriptPayment payment(debit->item, debit->watch);
        aHost.inventory.ScriptCharge(debit->picker, debit->item, debit->count, payment.For(debit->source),
                                     debit->world);
    }
    else if (auto gift = aResult.gift)
    {
        auto form = m_ports.inventory.DescribeItem(gift->item, ItemNames::All);
        gift->key = form.key;
        static_cast<void>(Grant(*gift, GrantCause::Story, std::move(form.name)));
    }
    else if (!aResult.purchase.empty())
        aHost.inventory.BoughtOrSold(loop, aPlayer, aResult.purchase);
    if (const auto& amount = aResult.amount)
    {
        aHost.inventory.Transferred(loop, aPlayer, *amount, m_live->inventory, aResult.other);
        if (m_ports.crime && aResult.source)
            aHost.crime.Removed(loop, aHost.inventory.Player(aPlayer).body, *aResult.source, aResult.action,
                                aResult.owner, *amount);
        const auto base = amount->item.base;
        const auto form =
            aCredited || amount->delta <= 0 ? ItemInfo{} : m_ports.inventory.DescribeItem(base, ItemNames::All);
        const auto credit = CreditHolderTake(*amount, aResult.source, aResult.other, form.key, aCredited);
        if (credit.announce)
            aHost.tools.PartyItem(loop, amount->item, form.name, aPlayer);
        if (credit.shareKey)
            static_cast<void>(Grant({base, 1, true}, GrantCause::Personal));
    }
    if (aResult.selection)
        m_live->scripts.RecordGift(loop, aPlayer, *aResult.selection);
}
} // namespace Coop
