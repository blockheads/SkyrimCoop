#pragma once
#include <Messages/CharacterSheetMessages.h>
#include <core/GameLoop.h>
#include <core/Session.h>
#include <deque>
#include <party/RewardPort.h>
#include <party/rules/Rewards.h>
#include <span>

namespace Coop
{
// The record owns the only cursor. These are transient deliveries on this connection.
class HostRewards
{
  public:
    // A host grant is an observation. Sample once per batch before publishing another save.
    void Changed()
    {
        m_changed = true;
    }
    [[nodiscard]] bool Settled() const
    {
        return !m_changed && !m_observed;
    }
    void Observe(RewardPort& aPort, uint64_t aNow);
    [[nodiscard]] std::optional<CharacterSheet> TakeSheet();
    void Arrived(PlayerId aPlayer, uint64_t aHistory);
    void Leave(PlayerId aPlayer);
    void Offer(Session& aSession, PlayerId aPlayer, ActorLife aBody, CharacterId aCharacter, uint64_t aIndex,
               const StoryReward& aReward);
    [[nodiscard]] bool Accept(PlayerId aPlayer, uint64_t aThrough, uint64_t aReceived, std::span<const Gift> aHistory);

  private:
    struct Delivery
    {
        uint64_t history{};
        std::optional<ActorLife> sent;
    };
    std::map<PlayerId, Delivery> m_deliveries;
    RewardRetry m_read;
    bool m_changed{};
    std::optional<CharacterSheet> m_observed;
};

class Rewards
{
  public:
    void Installed(GameLoop, CharacterId aCharacter)
    {
        m_character = aCharacter;
    }
    [[nodiscard]] bool NeedsSheet() const
    {
        return m_waiting;
    }
    [[nodiscard]] bool Checkpoint(GameLoop, Payloads::CharacterUpdate& aReport);
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    void BetweenFrames(GameLoop, RewardPort& aPort, Session& aSession, ActorLife aLocal, uint64_t aNow);

  private:
    void Personal(RewardPort& aPort, ActorLife aLocal, uint64_t aNow);
    [[nodiscard]] bool Finished(RewardPort& aPort, const Payloads::RewardDelivery& aNext, uint64_t aNow);

    CharacterId m_character{};
    std::deque<Payloads::RewardDelivery> m_personal;
    std::deque<Payloads::RewardDelivery> m_pending;
    uint64_t m_finished{}, m_started{};
    std::shared_ptr<std::atomic_bool> m_completed;
    std::optional<ActorLife> m_reported;
    RewardRetry m_personalRetry, m_retry;
    bool m_waiting{};
};
} // namespace Coop
