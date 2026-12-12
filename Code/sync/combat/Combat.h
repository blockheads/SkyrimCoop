#pragma once
#include <combat/CombatPort.h>
#include <core/GameLoop.h>
#include <core/Posted.h>
#include <core/Session.h>

namespace Coop
{
class Combat
{
  public:
    Combat(Session& aSession, CombatPort* apPort) : m_session(aSession), m_pPort(apPort)
    {
    }
    void Update(GameLoop, const CopyView& aView, uint64_t aNow);
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    void BetweenFrames(GameLoop, const CopyView& aView, std::span<const ActorSource> aSources, uint64_t aNow);
    void Shutdown(GameLoop);
    [[nodiscard]] bool InCombat(const CopyView& aView, PlayerId aPlayer) const;

  private:
    struct Input final : CombatCallbacks
    {
        void Landed(Strike aStrike) override
        {
            strikes.Post(aStrike);
        }
        void LostHealth(ActorLife aNpc, ActorLife aPlayer, float aDamage) override
        {
            injuries.Post({aPlayer, aNpc, aDamage});
        }
        Posted<Strike> strikes;
        Posted<Strike> injuries;
    };
    struct Pending
    {
        Strike hit;
        uint64_t until{};
    };
    void Deliver(const CopyView& aView, uint64_t aNow);
    void Capture(const CopyView& aView, uint64_t aNow);
    void RefreshEnemies(const CopyView& aView, uint64_t aNow);
    Session& m_session;
    CombatPort* m_pPort;
    std::shared_ptr<Input> m_input{std::make_shared<Input>()};
    std::map<SubjectId, Fight> m_seen;
    std::map<SubjectId, Fight> m_fights;
    std::vector<Pending> m_pending;
    std::map<SubjectId, uint64_t> m_received;
    std::map<std::pair<SubjectId, SubjectId>, FriendlyHits> m_friendly;
    Opponents m_enemies;
    std::map<SubjectId, ActorLife> m_health;
    uint64_t m_sequence{};
    uint64_t m_next{};
};
} // namespace Coop
