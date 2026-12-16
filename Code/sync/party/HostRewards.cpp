#include <core/Lookup.h>
#include <party/Rewards.h>
#include <party/rules/Delivery.h>
#include <party/rules/Rewards.h>
#include <utility>

namespace Coop
{
void HostRewards::Observe(RewardPort& aPort, uint64_t aNow)
{
    if (!ObserveHostReward(m_changed, m_observed.has_value(), m_read.next, aNow))
        return;
    m_observed = aPort.ReadSheet();
    const auto result = HostSheet(m_observed.has_value(), m_read, aNow);
    m_read = result.retry;
    if (result.step == RewardStep::Retry)
        return;
    if (result.warning)
        aPort.Warn(*result.warning, 0, {});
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
    auto* delivery = Find(m_deliveries, aPlayer);
    if (!apRepair || !delivery || !RequestRepair(aSession.Local(), aPlayer, delivery->lastRequest, aNow))
        return;
    delivery->lastRequest = aNow;
    HostOutput(aSession).SendTo(aPlayer, MessageFrom<NotifySheetRequest>({apRepair->id, apRepair->body}));
}

void HostRewards::Offer(Session& aSession, PlayerId aPlayer, ActorLife aBody, CharacterId aCharacter, uint64_t aIndex,
                        std::span<const Gift> aHistory)
{
    auto& delivery = m_deliveries[aPlayer];
    const auto offer = PlanRewardOffer(aHistory, aIndex, delivery.history, delivery.sent, aBody);
    if (!offer)
        return;
    delivery.offered = offer->end;
    delivery.sent = aBody;
    HostOutput out(aSession);
    for (auto i = aIndex; i < delivery.offered; ++i)
    {
        const auto& change = aHistory[i].change;
        if (!change)
            break;
        const Payloads::RewardDelivery next{aCharacter, i + 1, *change, offer->Quiet(i)};
        out.SendTo(aPlayer, MessageFrom<NotifyStoryReward>(next));
    }
}

bool HostRewards::Accept(PlayerId aPlayer, uint64_t aThrough, uint64_t aReceived)
{
    auto* delivery = Find(m_deliveries, aPlayer);
    const auto receipt = DecideReceipt(aThrough, aReceived,
                                       delivery && delivery->sent ? std::optional{delivery->offered} : std::nullopt);
    if (receipt == RewardReceipt::Reject)
        return false;
    if (receipt == RewardReceipt::Close && delivery)
        delivery->sent.reset();
    return true;
}
} // namespace Coop
