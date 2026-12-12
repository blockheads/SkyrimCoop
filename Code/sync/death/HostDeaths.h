#pragma once
#include <Values/PairedAction.h>
#include <core/Session.h>
#include <party/ActivityTypes.h>

namespace Coop
{
class HostDeaths
{
  public:
    explicit HostDeaths(Session& aSession) : m_out(aSession)
    {
    }
    [[nodiscard]] bool EndLife(const ActorFacts& aCurrent, ActorLife aVictim, const Fatality* apCredit);

  private:
    HostOutput m_out;
};
} // namespace Coop
