#include <Messages/JusticeMessages.h>
#include <algorithm>
#include <crime/Crime.h>
#include <utility>

namespace Coop
{
void HostCrime::Request(GameLoop, PlayerId aSender, const Offence& aAlarm, const ActorFacts& aPlayer,
                        const ActorFacts& aVictim)
{
    // The real player's 37423 and 51981 already run on the host.
    if (!m_port || aSender == m_host)
        return;
    auto& last = m_last[aSender];
    if (!ValidAlarm(aSender, aAlarm, aPlayer, aVictim, last.sequence))
        return;
    last.sequence = aAlarm.sequence;
    m_alarms.emplace_back(Proposal{aSender, aAlarm});
}

void HostCrime::TakenBy(GameLoop, const Taken& aTaken, ActorLife aPlayer)
{
    // The host's actual 40533 raises its own alarm. Judge the guest's grant before the host deletes the ref.
    if (m_port && aTaken.theft && aTaken.winner != m_host && !aTaken.stack.item.HasBinding())
        m_alarms.emplace_back(Theft{aPlayer, aTaken.object, aTaken.stack});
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
    if (aPlayer == m_host || (aOrder.thief != ActorLife{} && aOrder.thief != aBody))
        return;
    for (const auto& [key, count] : aBag)
        if (count > 0 && Evidence(key, aOrder.owner))
            m_evidence.push_back({aPlayer, aCharacter, aOrder.destination, {key, count}});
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
    // A crossing spend or another confiscation can have consumed some or all of this key.
    if (aRequested && !aCount)
        m_port->FailedDeposit(next.destination, {next.due.item, aRequested});
    if (!aCount || aCount >= aRequested)
        m_evidence.pop_front();
    else
        next.due.count = aRequested - aCount;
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
    // An accepted pickup is already in the departing character's bag.
    std::erase_if(m_alarms, [=](const auto& aRow) {
        const auto* proposal = std::get_if<Proposal>(&aRow);
        return proposal && proposal->sender == aPlayer;
    });
}
} // namespace Coop
