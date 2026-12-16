#pragma once
#include <combat/CombatTypes.h>
#include <core/Session.h>
#include <party/ActivityTypes.h>

namespace Coop
{
class HostCombat
{
  public:
    explicit HostCombat(Session& aSession) : m_out(aSession)
    {
    }
    void Hit(PlayerId aSender, const Strike& aHit, const ActorFacts& aAttacker, const ActorFacts& aVictim,
             ActionId aRide, ActionId aOtherRide);
    void Report(PlayerId aSender, const Fight& aFight, const ActorFacts& aActor, std::span<const ActorFacts> aEnemies);
    [[nodiscard]] bool Fighting(ActorLife aPlayer) const;
    void Gone(ActorLife aBody);
    void Retire(ActorLife aBody);
    void WriteSnapshot(PlayerId aRecipient);

  private:
    HostOutput m_out;
    std::map<SubjectId, Fight> m_fights;
    std::map<std::pair<SubjectId, LifeId>, uint64_t> m_last;
};
} // namespace Coop
