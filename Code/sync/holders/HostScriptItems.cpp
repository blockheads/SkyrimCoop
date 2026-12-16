#include <core/Lookup.h>
#include <holders/HostHolders.h>

namespace Coop
{
void HostHolders::Script(GameLoop, const ScriptAction& aMove, std::optional<Operation> aCharge)
{
    m_pending.push_back(QueueScript(m_host, aMove, aCharge));
}

HolderResult HostHolders::BlockedScript(ScriptMove& aMove, HolderBlock aReason, uint64_t aNow)
{
    const auto& action = aMove.action;
    const auto plan = WaitForHolder(aMove, aReason, aNow, m_pending.size() > 1 ? &m_pending[1] : nullptr);
    if (!aMove.waitingSince)
        aMove.waitingSince = aNow;
    if (plan.close && m_pPort->GiftOpen())
        m_pPort->CloseGift();
    if (plan.expired)
    {
        if (plan.warn)
            m_pPort->Exhausted(ProviderWork::ScriptTransfer, action.target.actor);
        auto item = m_pPort->ItemName(action.item);
        if (item.empty())
            item = "item " + std::to_string(static_cast<uint64_t>(action.item));
        m_pending.pop_front();
        return {.refusal = "Could not finish moving " + item + ". The container was unavailable."};
    }
    if (plan.advance)
    {
        std::swap(m_pending.front(), m_pending[1]);
        return {};
    }
    return {true};
}

HolderResult HostHolders::ApplyScript(ScriptMove& aMove, const Taker& aPlayer, const Bag& aBag, const ActorRole* apRole,
                                      std::span<const ActorSource> aSources, const Bag* apOther, uint64_t aNow)
{
    const auto& action = aMove.action;
    const auto finish = [&] {
        m_pending.pop_front();
        return HolderResult{};
    };
    auto plan = BeginScriptMove(aMove, aPlayer, apRole, aSources, apOther != nullptr, m_pPort != nullptr);
    if (plan.route == ScriptRoute::Gift)
    {
        m_pending.pop_front();
        return {.gift = plan.gift};
    }
    if (plan.route == ScriptRoute::Stop)
        return finish();
    auto& target = plan.target;
    HolderRead before;
    if (plan.route == ScriptRoute::Holder)
    {
        if (!m_pPort || !target)
            return finish();
        if (m_pPort->GiftOpen())
            return BlockedScript(aMove, HolderBlock::Reader, aNow);
        auto read = plan.prepare ? m_pPort->PrepareHolder(*target) : m_pPort->Read(*target);
        if (const auto block = CheckScriptRead(aMove, plan.prepare, read))
            return BlockedScript(aMove, *block, aNow);
        if (!read)
            return BlockedScript(aMove, HolderBlock::Reader, aNow);
        aMove.handle = target->handle = read->handle;
        before = std::move(*read);
    }
    const auto& items = plan.route == ScriptRoute::Players && apOther ? *apOther : before.items;
    if (aMove.parts.empty())
        aMove.parts = PlanScriptStacks(action, aBag, items);
    if (aMove.next >= aMove.parts.size())
        return finish();
    auto& due = aMove.parts[aMove.next];
    if (!CanMoveScriptStack(action.operation, due, aBag, items))
        return finish();
    auto amount = due;
    if (target)
    {
        const auto* held = Find(before.items, amount.item);
        const HolderEdit edit{amount.item, held ? *held : 0, -amount.delta};
        auto after = m_pPort->Change(*target, edit);
        if (!after)
            return BlockedScript(aMove, HolderBlock::Reader, aNow);
        amount.delta = ObservedMove(edit, before, *after);
        if (after->handle == target->handle)
            Remember(*target, std::move(*after));
        for (auto& [id, shop] : m_shops)
            if (AffectsShop(shop, target->id))
                shop.refresh = true;
        if (!amount.delta)
            return finish();
    }

    // The next step must see the ledger after this change and resolve the holder anew.
    aMove.waitingSince.reset();
    const auto credit = CreditScript(aMove, amount.delta);
    due.delta = credit.left;
    aMove.next = credit.next;
    if (credit.more)
        m_pending.front().credited = true;
    else
        m_pending.pop_front();
    return {.waiting = credit.more, .amount = std::move(amount), .other = plan.other};
}
} // namespace Coop
