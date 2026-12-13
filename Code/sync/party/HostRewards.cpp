#include <core/Lookup.h>
#include <party/Rewards.h>
#include <party/rules/Rewards.h>
#include <utility>

namespace Coop
{
void HostRewards::Observe(RewardPort& aPort, uint64_t aNow)
{
    if (!m_changed || m_observed || aNow < m_read.next)
        return;
    m_observed = aPort.ReadSheet();
    if (!m_observed)
    {
        if (m_read.Retry(aNow))
            return;
        // The host's actual character is in the native save. Never hold saves indefinitely.
        aPort.Warn(RewardProblem::HostUnreadable, 0, {});
    }
    m_read = {};
    m_changed = false;
}

std::optional<CharacterSheet> HostRewards::TakeSheet()
{
    return std::exchange(m_observed, {});
}

void HostRewards::Arrived(PlayerId aPlayer, uint64_t aHistory)
{
    m_deliveries[aPlayer] = {aHistory};
}

void HostRewards::Leave(PlayerId aPlayer)
{
    m_deliveries.erase(aPlayer);
}

void HostRewards::RefusedFields(Session& aSession, PlayerId aPlayer, const ScriptFieldUpdate* apRepair, uint64_t aNow)
{
    ++m_refusals;
    if (!apRepair || aPlayer == aSession.Local())
        return;
    auto* delivery = Find(m_deliveries, aPlayer);
    if (!delivery || !CanRequestSheet(aNow, delivery->lastRequest))
        return;
    delivery->lastRequest = aNow;
    HostOutput(aSession).SendTo(aPlayer, MessageFrom<NotifySheetRequest>({apRepair->id, apRepair->body}));
}

void HostRewards::Offer(Session& aSession, PlayerId aPlayer, ActorLife aBody, CharacterId aCharacter, uint64_t aIndex,
                        std::span<const Gift> aHistory)
{
    auto& delivery = m_deliveries[aPlayer];
    if (delivery.sent == aBody)
        return;
    delivery.offered = RewardEnd(aHistory, aIndex);
    delivery.sent = aBody;
    HostOutput out(aSession);
    for (auto i = aIndex; i < delivery.offered; ++i)
    {
        const auto& change = aHistory[i].change;
        if (!change)
            break;
        const Payloads::RewardDelivery next{aCharacter, i + 1, *change, i < delivery.history};
        out.SendTo(aPlayer, MessageFrom<NotifyStoryReward>(next));
    }
}

bool HostRewards::Accept(PlayerId aPlayer, uint64_t aThrough, uint64_t aReceived)
{
    auto* delivery = Find(m_deliveries, aPlayer);
    // Never save an unmarked checkpoint containing an in-flight gain against the old cursor.
    if (!aThrough)
        return !delivery || !delivery->sent;
    if (!delivery || !delivery->sent || !AcceptReward(aThrough, aReceived, delivery->offered))
        return false;
    if (aThrough == delivery->offered)
        delivery->sent.reset();
    return true;
}
} // namespace Coop
