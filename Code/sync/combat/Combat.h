#pragma once
#include <combat/CombatPort.h>
#include <core/GameLoop.h>
#include <core/Posted.h>
#include <core/Session.h>
#include <set>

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
    void Spell(GameLoop, ActorLife aCaster, ActorLife aVictim, uint64_t aNow);
    // This player's spell reached another game's actor: its bar shows with the health it loses.
    void Reached(GameLoop, const CopyView& aView, ActorLife aVictim, uint64_t aNow);
    void Pardoned(GameLoop, std::span<const ActorLife> aFighters);
    [[nodiscard]] CombatLosses Losses() const
    {
        return m_losses;
    }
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
        void Stopped(ActorLife aCopy) override
        {
            stopped.Post(aCopy);
        }
        Posted<ActorLife> stopped;
        void Killed(KillCredit aCredit) override
        {
            kills.Post(aCredit);
        }
        Posted<KillCredit> kills;
        Posted<Strike> strikes;
        Posted<Strike> injuries;
    };
    struct Pending
    {
        Strike hit;
        uint64_t until{};
    };
    HitResult Apply(const Strike& aHit, uint64_t aNow, bool aProvoke);
    void Deliver(const CopyView& aView, uint64_t aNow);
    void Present(const CopyView& aView, uint64_t aNow);
    void Capture(const CopyView& aView, uint64_t aNow);
    void RefreshEnemies(const CopyView& aView, uint64_t aNow);
    Session& m_session;
    CombatPort* m_pPort;
    std::shared_ptr<Input> m_input{std::make_shared<Input>()};
    CombatLosses m_losses;
    struct Display
    {
        ActorKey binding;
        uint64_t until{};
        bool dead{};
        bool ready{};
    };
    std::map<SubjectId, Display> m_display;
    std::set<SubjectId> m_changed;
    std::map<SubjectId, Fight> m_seen;
    std::map<SubjectId, Fight> m_fights;
    std::vector<Pending> m_pending;
    std::set<std::pair<SubjectId, LifeId>> m_credited;
    struct Defeat
    {
        KillCredit credit;
        uint64_t until{};
        bool submitted{};
    };
    std::vector<Defeat> m_defeats;
    std::vector<Defeat> m_unconfirmed;
    using LifeKey = std::pair<SubjectId, LifeId>;
    std::map<LifeKey, uint64_t> m_received;
    std::map<std::pair<LifeKey, LifeKey>, FriendlyHits> m_friendly;
    Opponents m_enemies;
    std::map<SubjectId, ActorLife> m_pardoned;
    struct Meter
    {
        ActorLife body;
        float before{};
        uint64_t until{};
        bool asked{};
    };
    std::optional<Meter> m_health;
    uint64_t m_sequence{};
    uint64_t m_next{};
};
} // namespace Coop
