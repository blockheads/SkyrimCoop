#include <core/Lookup.h>
#include <holders/HostHolders.h>

namespace Coop
{
void HostHolders::Script(GameLoop, const ScriptAction& aMove, std::optional<Operation> aCharge)
{
    // A following RemoveItem without a destination must see a delayed AddItem or withdrawal.
    if (aCharge)
        m_pending.push_back({aMove.player, ScriptDebit{*aCharge, aMove.item, aMove.count, aMove.watch}});
    else
        m_pending.push_back({aMove.player, ScriptMove{aMove}});
}

HolderResult HostHolders::ApplyScript(ScriptMove& aMove, const Taker& aPlayer, const Bag& aBag, const ActorRole* apRole,
                                      std::span<const ActorSource> aSources, const Bag* apOther)
{
    auto& action = aMove.action;
    const auto finish = [&] {
        m_pending.pop_front();
        return HolderResult{};
    };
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
        auto read = m_pPort->Read(*target);
        if (!read)
            return {true};
        if (!read->handle || (aMove.handle && read->handle != aMove.handle))
            return finish();
        aMove.handle = target->handle = read->handle;
        before = std::move(*read);
    }
    auto amount = NextScriptStack(action, aBag, otherPlayer ? *apOther : before.items);
    if (!amount)
        return finish();
    if (target)
    {
        const auto* held = Find(before.items, amount->item);
        const HolderEdit edit{amount->item, held ? *held : 0, -amount->delta};
        auto after = m_pPort->Change(*target, edit);
        if (!after)
            return {true};
        amount->delta = ObservedMove(edit, before, *after);
        if (after->handle == target->handle)
            Remember(*target, std::move(*after));
        for (auto& [id, shop] : m_shops)
            if (shop.merchant.id == target->id || shop.chest.id == target->id)
                shop.refresh = true;
        if (!amount->delta)
            return finish();
    }

    // The next step must see the ledger after this change and resolve the holder anew.
    action.count -= static_cast<uint32_t>(amount->delta < 0 ? -amount->delta : amount->delta);
    const bool more = action.count != 0;
    if (more)
        m_pending.front().credited = true;
    else
        m_pending.pop_front();
    return {.waiting = more, .amount = std::move(amount), .other = otherPlayer ? apRole->owner : PlayerId{}};
}
} // namespace Coop
