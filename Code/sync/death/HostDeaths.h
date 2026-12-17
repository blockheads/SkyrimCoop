#pragma once
#include <Values/PairedAction.h>
#include <core/Session.h>
#include <death/DeathTypes.h>
#include <party/ActivityTypes.h>
#include <span>

namespace Coop
{
struct ReturnOrder
{
    PlayerId player{};
    RecoveryStep step{};
    ActorLife body;
    Journey move;
};

class HostDeaths
{
  public:
    explicit HostDeaths(Session& aSession) : m_out(aSession), m_host(aSession.Local())
    {
    }
    [[nodiscard]] bool EndLife(const ActorFacts& aCurrent, ActorLife aVictim, const Fatality* apCredit,
                               ActorLife aKiller = {});
    void Life(PlayerId aPlayer, ActorLife aBody, bool aAlive);
    void Leave(PlayerId aPlayer);
    void Pause();
    [[nodiscard]] bool Active() const
    {
        return !m_down.empty();
    }
    [[nodiscard]] bool Wiped(size_t aPlaying) const
    {
        return m_wiped || (Active() && !m_standing && m_down.size() == aPlaying);
    }
    [[nodiscard]] std::vector<ReturnOrder> Update(std::span<const PartyLife> aParty, uint64_t aNow, bool aPaused);

  private:
    struct Fallen
    {
        ActorLife body;
        RecoveryClock clock;
        std::optional<Recovery> shown;
    };
    HostOutput m_out;
    PlayerId m_host;
    std::map<PlayerId, Fallen> m_down;
    bool m_wiped{};
    bool m_standing{};
};
} // namespace Coop
