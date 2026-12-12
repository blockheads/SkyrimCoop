#pragma once
#include <core/Session.h>
#include <kill_moves/PairTypes.h>
#include <party/Activities.h>

namespace Coop
{
class HostPairs
{
  public:
    HostPairs(Session& aSession, Activities& aRoles) : m_out(aSession), m_roles(aRoles)
    {
    }
    void Select(PlayerId aSender, const Attack& aAttack, const ActorFacts& aAttacker, const ActorFacts& aVictim);
    void Step(PlayerId aSender, const PairStep& aStep, const ActorFacts& aAttacker, const ActorFacts& aVictim);
    [[nodiscard]] bool Confirm(PlayerId aSender, const ActorFacts& aVictim);
    [[nodiscard]] std::optional<Fatality> Finish(PlayerId aSender, const Blow& aBlow, const ActorFacts& aAttacker,
                                                 const ActorFacts& aVictim);
    [[nodiscard]] std::optional<ActorLife> Gone(ActorLife aBody);
    void WriteSnapshot(PlayerId aPlayer);

  private:
    struct Held
    {
        Pair pair;
        bool confirmed{};
    };
    void Release(Pair& aPair);
    HostOutput m_out;
    Activities& m_roles;
    std::map<ActionId, Held> m_pairs;
    std::map<std::pair<SubjectId, LifeId>, uint64_t> m_swings;
};
} // namespace Coop
