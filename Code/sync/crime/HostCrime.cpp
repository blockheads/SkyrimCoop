#include <Messages/JusticeMessages.h>
#include <crime/Crime.h>
#include <utility>

namespace Coop
{
void HostCrime::Request(GameLoop, PlayerId aSender, const Offence& aAlarm, const ActorFacts& aPlayer,
                        const ActorFacts& aVictim)
{
    if (!m_port)
        return;
    auto& last = m_last[aSender];
    if (!ValidAlarm(aSender, aAlarm, aPlayer, aVictim, last.sequence))
        return;
    last.sequence = aAlarm.sequence;
    m_alarms.emplace_back(aSender, aAlarm);
}

void HostCrime::TakenBy(GameLoop, const Taken& aTaken, ActorLife aPlayer)
{
    // The host's actual 40533 raises its own alarm. Judge the guest's grant before the host deletes the ref.
    if (aTaken.winner != m_host && !aTaken.stack.item.HasBinding())
        m_thefts.emplace(aTaken.object, Receipt{aTaken.winner, {aPlayer, aTaken.object, aTaken.stack}});
}

void HostCrime::Removed(GameLoop, ActorLife aPlayer, const HolderTarget& aHolder, HolderAction aAction, ItemId aOwner,
                        const Amount& aMoved)
{
    if (auto theft = ContainerAlarm(aPlayer, aHolder, aAction, aOwner, aMoved))
        m_port->Steal(*theft);
}

void HostCrime::Update(GameLoop, CrimeInput& aInput)
{
    for (const auto line : aInput.lines.Drain())
        m_out.Broadcast(MessageFrom<NotifyBountyLine>(line), m_host);
    for (const auto sentence : aInput.sentences.Drain())
        m_out.Broadcast(MessageFrom<NotifyServedTime>(sentence), m_host);
}

void HostCrime::Collect(GameLoop, const Confiscation& aOrder, PlayerId aPlayer, ActorLife aBody, const Bag& aBag)
{
    if (aPlayer == m_host || (aOrder.thief != ActorLife{} && aOrder.thief != aBody))
        return;
    for (const auto& [key, count] : aBag)
        if (count > 0 && Evidence(key, aOrder.owner))
            m_evidence.push_back({aPlayer, aOrder.destination, {key, count}});
}

std::vector<SubjectId> HostCrime::Alarm(GameLoop, uint64_t aNow)
{
    for (const auto& [sender, alarm] : std::exchange(m_alarms, {}))
    {
        if (alarm.pickup != SubjectId{})
        {
            auto it = m_thefts.find(alarm.pickup);
            if (it != m_thefts.end() && it->second.winner == sender && it->second.theft.player == alarm.player)
            {
                auto receipt = m_thefts.extract(it);
                if (!receipt.mapped().until || aNow < receipt.mapped().until)
                    m_port->Steal(receipt.mapped().theft);
            }
        }
        else if (!alarm.lock)
            m_port->Pickpocket(alarm.player, alarm.victim);
        else if (m_last.contains(sender) && CheckLock(alarm, m_last.at(sender).caught) &&
                 m_port->TryLock(alarm.player, alarm.lock))
        {
            if (auto it = m_last.find(sender); it != m_last.end())
            {
                it->second.caught = alarm.opening;
                m_out.SendTo(sender, MessageFrom<NotifyLockCaught>({alarm.opening}));
            }
        }
    }
    // Wait only on an owned reference, never on an ordinary pickup. An absent alarm (permission,
    // native refusal or lost player) must still let the host retire the reference and save.
    std::vector<SubjectId> held;
    for (auto it = m_thefts.begin(); it != m_thefts.end();)
    {
        auto& [object, receipt] = *it;
        if (!receipt.until && m_port->Owned(object))
            receipt.until = aNow + 1500;
        if (aNow >= receipt.until)
            it = m_thefts.erase(it);
        else
        {
            held.push_back(object);
            ++it;
        }
    }
    return held;
}

void HostCrime::Returned(GameLoop, int32_t aCount)
{
    auto& next = m_evidence.front();
    if (!aCount)
        m_port->FailedDeposit(next.destination, next.due);
    if (!aCount || aCount >= next.due.count)
        m_evidence.pop_front();
    else
        next.due.count -= aCount;
}

void HostCrime::Observe(PartyCrime aState, CrimePort& aPort)
{
    const bool changed = m_state != aState;
    if (changed)
    {
        m_state = std::move(aState);
        m_out.Publish(MessageFrom<NotifyPartyCrime>(*m_state));
    }
    aPort.Maintain(changed);
}

void HostCrime::Snapshot(GameLoop, PlayerId aPlayer)
{
    if (m_state && aPlayer != m_host)
        m_out.SendTo(aPlayer, MessageFrom<NotifyPartyCrime>(*m_state));
}

void HostCrime::Leave(GameLoop, PlayerId aPlayer)
{
    m_last.erase(aPlayer);
    std::erase_if(m_thefts, [=](const auto& aRow) { return aRow.second.winner == aPlayer; });
    std::erase_if(m_alarms, [=](const auto& aRow) { return aRow.first == aPlayer; });
    std::erase_if(m_evidence, [=](const auto& aRow) { return aRow.player == aPlayer; });
}
} // namespace Coop
