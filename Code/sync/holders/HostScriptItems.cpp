#include <core/Lookup.h>
#include <holders/HostHolders.h>

namespace Coop
{
void HostHolders::Script(GameLoop, const ScriptAction& aMove, std::optional<Operation> aCharge)
{
    // A following RemoveItem without a destination must see a delayed AddItem or withdrawal.
    if (aCharge)
    {
        // A shared bill belongs to the host queue even when the picker leaves. Keep the
        // original picker for distributing remainders among the remaining players.
        const auto owner = *aCharge == Operation::WorldScript ? m_host : aMove.player;
        const ScriptDebit debit{aMove.player, *aCharge, aMove.item, aMove.count, aMove.watch,
                                aMove.operation == ScriptOp::Price};
        m_pending.push_back({owner, debit});
    }
    else if (aMove.operation == ScriptOp::Gift || aMove.operation == ScriptOp::Dress)
        m_pending.push_back({m_host, ScriptMove{aMove}});
    else
        m_pending.push_back({aMove.player, ScriptMove{aMove}});
}

HolderResult HostHolders::BlockedScript(ScriptMove& aMove, HolderBlock aReason, uint64_t aNow)
{
    const auto& action = aMove.action;
    if (!aMove.waitingSince)
    {
        aMove.waitingSince = aNow;
        // A GiftMenu holds its list across frames and cannot rebuild. Ordinary menu
        // readers release after one UI pass and the list change refreshes them.
        if (aReason == HolderBlock::Reader && m_pPort->GiftOpen())
            m_pPort->CloseGift();
    }
    if (!RetryHolder(aReason, aNow - *aMove.waitingSince))
    {
        if (aReason != HolderBlock::Replaced)
            m_pPort->Exhausted(ProviderWork::ScriptTransfer, action.target.actor);
        auto item = m_pPort->ItemName(action.item);
        if (item.empty())
            item = "item " + std::to_string(static_cast<uint64_t>(action.item));
        m_pending.pop_front();
        return {.refusal = "Could not finish moving " + item + ". The container was unavailable."};
    }
    // Only the next unrelated press can proceed. Never skip past another script or payment.
    if (aReason == HolderBlock::Missing && m_pending.size() > 1)
    {
        auto& next = m_pending[1];
        const auto* menu = std::get_if<HolderRequest>(&next.request);
        if (menu && IndependentChest(action, next.sender, *menu))
        {
            std::swap(m_pending.front(), next);
            return {};
        }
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
    if (action.operation == ScriptOp::Gift || action.operation == ScriptOp::Dress)
    {
        Gift gift{action.item, static_cast<int32_t>(action.count)};
        gift.dress = action.operation == ScriptOp::Dress;
        m_pending.pop_front();
        return {.gift = gift};
    }
    // The host already authenticated the character. A reader can outlast a return to life.
    // Leaving drops this player's orders, and a different character cannot inherit them.
    if (aPlayer.body.actor != action.character.actor)
        return finish();

    // Only an actual holder needs a native edit. Two players exchange recorded stacks directly.
    const auto other = action.target;
    const bool otherPlayer = apRole && apRole->player;
    if (otherPlayer && (!apOther || apRole->body != other || apRole->owner == action.player))
        return finish();
    std::optional<HolderTarget> target;
    HolderRead before;
    if (!otherPlayer && action.operation != ScriptOp::Add)
    {
        target = HostTarget({other.actor, other.life}, apRole, aSources);
        if (!target || !m_pPort)
            return finish();
        // A script may follow this edit with a change to either party inventory. Keep the script ordered.
        if (m_pPort->GiftOpen())
            return BlockedScript(aMove, HolderBlock::Reader, aNow);
        const bool placed = other.life == LifeId{} && !aMove.handle;
        auto read = placed ? m_pPort->PrepareHolder(*target) : m_pPort->Read(*target);
        if (!read)
            return BlockedScript(aMove, HolderBlock::Reader, aNow);
        if (placed && !read->handle)
            return BlockedScript(aMove, HolderBlock::Missing, aNow);
        if (!read->handle || (aMove.handle && read->handle != aMove.handle))
            return BlockedScript(aMove, HolderBlock::Replaced, aNow);
        aMove.handle = target->handle = read->handle;
        before = std::move(*read);
    }
    const auto& items = otherPlayer ? *apOther : before.items;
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
            if (shop.merchant.id == target->id || shop.chest.id == target->id)
                shop.refresh = true;
        if (!amount.delta)
            return finish();
    }

    // The next step must see the ledger after this change and resolve the holder anew.
    aMove.waitingSince.reset();
    due.delta -= amount.delta;
    if (!due.delta)
        ++aMove.next;
    const bool more = aMove.next < aMove.parts.size();
    if (more)
        m_pending.front().credited = true;
    else
        m_pending.pop_front();
    return {.waiting = more, .amount = std::move(amount), .other = otherPlayer ? apRole->owner : PlayerId{}};
}
} // namespace Coop
