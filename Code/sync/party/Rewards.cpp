#include <core/Lookup.h>
#include <party/Rewards.h>
#include <party/rules/Rewards.h>
#include <utility>

namespace Coop
{
void HostRewards::Observe(RewardPort& aPort)
{
    if (m_changed && !m_observed)
    {
        m_observed = aPort.ReadSheet();
        m_changed = !m_observed;
    }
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

void HostRewards::Offer(Session& aSession, PlayerId aPlayer, ActorLife aBody, CharacterId aCharacter, uint64_t aIndex,
                        const StoryReward& aReward)
{
    auto& delivery = m_deliveries[aPlayer];
    if (delivery.sent == aBody)
        return;
    const Payloads::RewardDelivery next{aCharacter, aIndex + 1, aReward, aIndex < delivery.history};
    HostOutput(aSession).SendTo(aPlayer, MessageFrom<NotifyStoryReward>(next));
    delivery.sent = aBody;
}

bool HostRewards::Accept(PlayerId aPlayer, uint64_t aThrough, uint64_t aReceived, std::span<const Gift> aHistory,
                         const CharacterSheet& aSheet)
{
    auto* delivery = Find(m_deliveries, aPlayer);
    const bool sent = delivery && delivery->sent;
    // Never save an unmarked checkpoint containing an in-flight gain against the old cursor.
    if (!aThrough)
        return !sent;
    if (!AcceptReward(aThrough, aReceived, sent, aHistory) || RevocationPending(*aHistory[aReceived].change, aSheet))
        return false;
    delivery->sent.reset();
    return true;
}

void Rewards::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    const auto* next = MessageAs<NotifyStoryReward>(aNotice);
    if (!next || next->id != m_character || next->id == CharacterId{} || !ValidAward(next->reward))
        return;
    if (!next->through)
    {
        m_personal.push_back(*next);
        return;
    }
    if (m_next && next->through <= m_next->through)
        return;
    m_next = *next;
    m_completed.reset();
    m_reported.reset();
    m_retry = 0;
}

void Rewards::BetweenFrames(GameLoop, RewardPort& aPort, Session& aSession, ActorLife aLocal, uint64_t aNow)
{
    if (!aSession.AcceptingInput())
        return;
    if (!m_personal.empty())
    {
        const auto& direct = m_personal.front();
        if (direct.picker != aLocal || aPort.Apply(direct.reward, false, std::make_shared<std::atomic_bool>(false)))
            m_personal.pop_front();
    }
    if (!m_next || m_reported == aLocal || aNow < m_retry)
        return;
    if (!m_completed)
    {
        auto done = std::make_shared<std::atomic_bool>(false);
        if (aPort.Apply(m_next->reward, m_next->quiet, done))
            m_completed = std::move(done);
        else
            m_retry = aNow + 1000;
        return;
    }
    if (!m_completed->load())
        return;

    // After completion retry observation only, even across a change of life.
    auto sheet = aPort.ReadSheet();
    if (!sheet || RevocationPending(m_next->reward, *sheet))
    {
        m_retry = aNow + 250;
        return;
    }
    RequestCharacterSheet report;
    report.id = m_next->id;
    report.body = aLocal;
    report.sheet = std::move(*sheet);
    report.through = m_next->through;
    aSession.Send(report);
    m_reported = aLocal;
}
} // namespace Coop
