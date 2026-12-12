#include <Messages/PartyToolsMessages.h>
#include <core/Lookup.h>
#include <holders/HostHolders.h>
#include <tools/rules/Chat.h>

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
        m_pending.push_back({owner, ScriptDebit{aMove.player, *aCharge, aMove.item, aMove.count, aMove.watch}});
    }
    else if (aMove.operation == ScriptOp::Gift)
        m_pending.push_back({m_host, ScriptMove{aMove}});
    else
        m_pending.push_back({aMove.player, ScriptMove{aMove}});
}

HolderResult HostHolders::ApplyScript(ScriptMove& aMove, const Taker& aPlayer, const Bag& aBag, const ActorRole* apRole,
                                      std::span<const ActorSource> aSources, const Bag* apOther, uint64_t aNow)
{
    const auto& action = aMove.action;
    const auto finish = [&] {
        m_pending.pop_front();
        return HolderResult{};
    };
    if (action.operation == ScriptOp::Gift)
    {
        const Gift gift{action.item, static_cast<int32_t>(action.count)};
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
    const auto refused = [&] {
        auto item = m_pPort->ItemName(action.item);
        if (item.empty())
            item = "item " + std::to_string(static_cast<uint64_t>(action.item));
        const auto text = ChatText("Could not finish moving " + item + ". The container was unavailable.");
        m_out.SendTo(action.player, MessageFrom<NotifyChatLine>({{}, text}));
        return finish();
    };
    // Ordinary item menu readers cover a single UI pass. A GiftMenu holds its list
    // across frames and cannot rebuild, so request its close before trying again.
    enum class Block { Reader, Missing };
    const auto wait = [&](Block aBlock) {
        if (!aMove.waitingSince)
        {
            aMove.waitingSince = aNow;
            if (aBlock == Block::Reader)
                m_pPort->CloseGift();
        }
        const auto limit = aBlock == Block::Missing ? 2000u : 30000u;
        if (aNow - *aMove.waitingSince >= limit)
        {
            m_pPort->Exhausted(ProviderWork::ScriptTransfer, other.actor);
            return refused();
        }
        // Preserve script order and both sides of an exchange. Only the adjacent,
        // independent chest can make progress while the original target is absent.
        if (aBlock == Block::Missing && m_pending.size() > 1)
        {
            auto& next = m_pending[1];
            const auto* menu = std::get_if<HolderRequest>(&next.request);
            if (menu && IndependentChest(action, next.sender, *menu))
            {
                std::swap(m_pending.front(), next);
                return HolderResult{};
            }
        }
        return HolderResult{true};
    };
    std::optional<HolderTarget> target;
    HolderRead before;
    if (!otherPlayer && action.operation != ScriptOp::Add)
    {
        target = HostTarget({other.actor, other.life}, apRole, aSources);
        if (!target || !m_pPort)
            return finish();
        const bool placed = other.life == LifeId{} && !aMove.handle;
        auto read = placed ? m_pPort->PrepareDeposit(*target) : m_pPort->Read(*target);
        if (!read)
            return wait(Block::Reader);
        if (placed && !read->handle)
            return wait(Block::Missing);
        if (!read->handle || (aMove.handle && read->handle != aMove.handle))
            return refused();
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
            return wait(Block::Reader);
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
