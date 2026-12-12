#include <Messages/HolderMessages.h>
#include <Messages/InventoryMessages.h>
#include <core/Lookup.h>
#include <holders/HostHolders.h>
#include <utility>

namespace Coop
{
void HostHolders::Request(GameLoop, PlayerId aSender, const HolderRequest& aRequest)
{
    if (!m_pPort)
        return;
    auto& last = m_last[aSender];
    if (aRequest.press <= last)
        return;
    last = aRequest.press;
    m_pending.push_back({aSender, aRequest});
}

void HostHolders::Remember(HolderTarget aTarget, HolderRead aRead, PlayerId aReader)
{
    auto [it, inserted] = m_known.try_emplace(aTarget.id);
    auto& row = it->second;
    row.target = aTarget;
    row.target.handle = aRead.handle;
    row.refresh = false;
    if (inserted || row.contents.items != aRead.items)
    {
        row.contents = {aTarget.id, m_out.NewAction(), std::move(aRead.items)};
        row.changed = true;
    }
    if (aReader != PlayerId{})
        row.readers.insert(aReader);
}

HolderResult HostHolders::Apply(GameLoop, const Taker& aPlayer, const Bag& aBag, const ActorRole* apRole,
                                std::span<const ActorSource> aSources)
{
    const auto& [sender, request] = m_pending.front();
    const auto reject = [&](Reason aReason) {
        m_out.SendTo(sender, MessageFrom<NotifyUnavailable>({request.holder.object, aReason}));
        m_pending.pop_front();
        return HolderResult{};
    };
    if (!request.move)
    {
        m_open.erase(sender);
        if (request.holder == HolderId{})
        {
            m_pending.pop_front();
            return {};
        }
    }
    if (!CanUseHolder(aPlayer, request))
        return reject(Reason::Ineligible);
    auto target = RequestedTarget(request, Find(m_open, sender), apRole, aSources);
    if (!target)
        return reject(Reason::Gone);
    auto seen = m_pPort->Read(*target);
    if (!seen)
        return {true};
    if (!seen->handle)
        return reject(Reason::Gone);
    target->handle = seen->handle;
    if (!request.move)
    {
        m_open[sender] = {request.actor, request.holder, seen->handle};
        Remember(*target, std::move(*seen), sender);
        m_pending.pop_front();
        return {};
    }

    const auto plan = PlanHolderMove(*request.move, *seen, aBag);
    if (!plan)
    {
        Remember(*target, std::move(*seen), sender);
        return reject(Reason::Insufficient);
    }

    // 16059 consumes only one real list at a time. Each further call needs a fresh count and list.
    auto edit = plan->edit;
    int32_t moved = 0;
    for (int chunk = 0; edit.delta && chunk < 256; ++chunk)
    {
        auto after = m_pPort->Change(*target, edit);
        if (!after)
        {
            if (!moved)
                return {true};
            break;
        }
        const auto amount = ObservedMove(edit, *seen, *after);
        seen = std::move(after);
        if (!amount)
            break;
        moved += amount;
        edit.delta += amount;
        const auto* current = Find(seen->items, edit.item);
        edit.before = current ? *current : 0;
        if (edit.delta < -edit.before)
            break;
    }
    if (seen->handle)
        Remember(*target, std::move(*seen), sender);
    if (!moved)
        return reject(Reason::TransferFailed);
    m_pending.pop_front();
    return {false, Amount{plan->carried, moved}};
}

void HostHolders::Refresh(GameLoop, const std::set<uint32_t>& aChanged)
{
    for (auto it = m_known.begin(); it != m_known.end();)
    {
        const auto current = it++;
        auto& row = current->second;
        if (row.refresh || aChanged.contains(row.target.form))
        {
            auto seen = m_pPort->Read(row.target);
            row.refresh = !seen;
            if (!seen)
                continue;
            if (!seen->handle)
            {
                m_known.erase(current);
                continue;
            }
            Remember(row.target, std::move(*seen), {});
        }
        // Take All can touch dozens of rows in one frame. Publish just the final contents.
        if (std::exchange(row.changed, false))
            m_out.Publish(MessageFrom<NotifyHolderContents>(row.contents));
        else
            for (const auto player : row.readers)
                m_out.SendTo(player, MessageFrom<NotifyHolderContents>(row.contents));
        row.readers.clear();
    }
}

void HostHolders::WriteSnapshot(GameLoop, PlayerId aPlayer)
{
    // A transfer can outlive a script edit, an unload or even this holder. Verify before sending.
    for (auto& [id, row] : m_known)
    {
        row.refresh = true;
        row.readers.insert(aPlayer);
    }
}

void HostHolders::Leave(GameLoop, PlayerId aPlayer)
{
    m_open.erase(aPlayer);
    m_last.erase(aPlayer);
    std::erase_if(m_pending, [aPlayer](const HolderOrder& aOrder) { return aOrder.sender == aPlayer; });
}

void HostHolders::Retire(GameLoop, ActorLife aBody)
{
    const HolderId id{aBody.actor, aBody.life};
    m_known.erase(id);
    std::erase_if(m_open, [=](const auto& aRow) { return aRow.second.id == id || aRow.second.actor == aBody; });
}
} // namespace Coop
