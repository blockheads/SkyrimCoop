#include <Messages/JusticeMessages.h>
#include <algorithm>
#include <crime/Crime.h>
#include <crime/rules/Punishment.h>
#include <utility>

namespace Coop
{
void HostCrime::Request(GameLoop, PlayerId aSender, const Offence& aAlarm, const ActorFacts& aPlayer,
                        const ActorFacts& aVictim)
{
    if (!m_port)
        return;
    const auto known = m_last.find(aSender);
    if (!AcceptAlarm(m_host, aSender, aAlarm, aPlayer, aVictim, known == m_last.end() ? 0 : known->second.sequence))
        return;
    m_last[aSender].sequence = aAlarm.sequence;
    m_alarms.emplace_back(Proposal{aSender, aAlarm});
}

void HostCrime::TakenBy(GameLoop, const Taken& aTaken, ActorLife aPlayer)
{
    if (!m_port)
        return;
    if (auto theft = PickupAlarm(m_host, aTaken, aPlayer))
        m_alarms.emplace_back(std::move(*theft));
}

void HostCrime::Removed(GameLoop, ActorLife aPlayer, const HolderTarget& aHolder, HolderAction aAction, ItemId aOwner,
                        const Amount& aMoved)
{
    if (auto theft = ContainerAlarm(aPlayer, aHolder, aAction, aOwner, aMoved))
        m_port->Steal(*theft);
}

std::vector<JailSentence> HostCrime::Update(GameLoop, CrimeInput& aInput)
{
    for (const auto line : aInput.lines.Drain())
        m_out.Broadcast(MessageFrom<NotifyBountyLine>(line), m_host);
    auto sentences = aInput.sentences.Drain();
    for (const auto sentence : sentences)
        m_out.Broadcast(MessageFrom<NotifyServedTime>({sentence.bounty}), m_host);
    return sentences;
}

void HostCrime::Collect(GameLoop, const Confiscation& aOrder, PlayerId aPlayer, CharacterId aCharacter, ActorLife aBody,
                        const Bag& aBag)
{
    for (auto& due : CollectEvidence(m_host, aPlayer, aBody, aOrder, aBag))
        m_evidence.push_back({aPlayer, aCharacter, aOrder.destination, std::move(due)});
}

bool HostCrime::Returning(CharacterId aCharacter) const
{
    return std::ranges::find(m_evidence, aCharacter, &Return::character) != m_evidence.end();
}

void HostCrime::Alarm(GameLoop)
{
    for (const auto& deed : std::exchange(m_alarms, {}))
    {
        if (const auto* theft = std::get_if<Theft>(&deed))
        {
            m_port->Steal(*theft);
            continue;
        }
        const auto& [sender, alarm] = std::get<Proposal>(deed);
        const auto player = m_last.find(sender);
        if (player == m_last.end())
            continue;
        if (!alarm.lock)
        {
            m_port->Pickpocket(alarm.player, alarm.victim);
            continue;
        }
        if (!CheckLock(alarm, player->second.roll))
            continue;
        player->second.roll = {alarm.lock, alarm.opening};
        if (m_port->TryLock(alarm.player, alarm.lock))
        {
            // The native call can close the connection.
            if (const auto it = m_last.find(sender); it != m_last.end())
            {
                it->second.roll.caught = true;
                m_out.SendTo(sender, MessageFrom<NotifyLockCaught>({alarm.opening}));
            }
        }
    }
}

void HostCrime::Returned(GameLoop, int32_t aRequested, int32_t aCount)
{
    auto& next = m_evidence.front();
    const auto progress = CountReturned(aRequested, aCount);
    if (progress.failed)
        m_port->FailedDeposit(next.destination, {next.due.item, aRequested});
    if (progress.left)
        next.due.count = progress.left;
    else
        m_evidence.pop_front();
}

bool HostCrime::Observe(PartyCrime aState)
{
    const bool changed = m_state != aState;
    if (changed)
    {
        m_state = std::move(aState);
        m_out.Publish(MessageFrom<NotifyPartyCrime>(*m_state));
    }
    return changed;
}

void HostCrime::Snapshot(GameLoop, PlayerId aPlayer)
{
    if (m_state && aPlayer != m_host)
        m_out.SendTo(aPlayer, MessageFrom<NotifyPartyCrime>(*m_state));
}

void HostCrime::Leave(GameLoop, PlayerId aPlayer)
{
    m_last.erase(aPlayer);
    std::erase_if(m_alarms, [=](const auto& aRow) {
        const auto* proposal = std::get_if<Proposal>(&aRow);
        return WithdrawsAlarm(proposal ? std::optional{proposal->sender} : std::nullopt, aPlayer);
    });
}
} // namespace Coop
