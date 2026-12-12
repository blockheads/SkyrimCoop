#pragma once
#include <Messages/CharacterSheetMessages.h>
#include <core/GameLoop.h>
#include <core/Session.h>
#include <party/RewardPort.h>
#include <span>

namespace Coop
{
// The record owns the only cursor. These are transient deliveries on this connection.
class HostRewards
{
  public:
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
};

class Rewards
{
  public:
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    void BetweenFrames(GameLoop, RewardPort& aPort, Session& aSession, ActorLife aLocal, uint64_t aNow);

  private:
    std::optional<Payloads::RewardDelivery> m_next;
    std::shared_ptr<std::atomic_bool> m_completed;
    std::optional<ActorLife> m_reported;
    uint64_t m_retry{};
};
} // namespace Coop
