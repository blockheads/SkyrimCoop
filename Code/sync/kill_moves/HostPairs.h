#pragma once
#include <core/Session.h>
#include <kill_moves/PairTypes.h>
#include <party/Activities.h>

namespace Coop
{
class KillMoves;

class HostPairs
{
  public:
    HostPairs(Session& aSession, Activities& aRoles, KillMoves& aLocal)
        : m_out(aSession), m_roles(aRoles), m_local(aLocal)
    {
    }
    [[nodiscard]] bool Settled() const
    {
        return m_pairs.empty();
    }
    void Select(PlayerId aSender, const Attack& aAttack, const ActorFacts& aAttacker, const ActorFacts& aVictim);
    // Like Gone, returns an early owner confirmation to reconcile without a credited blow.
    [[nodiscard]] std::optional<ActorLife> Step(PlayerId aSender, const PairStep& aStep, const ActorFacts& aAttacker,
                                                const ActorFacts& aVictim);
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
    KillMoves& m_local;
    std::map<ActionId, Held> m_pairs;
    std::map<std::pair<SubjectId, LifeId>, uint64_t> m_swings;
};
} // namespace Coop
