#pragma once
#include <core/Session.h>
#include <party/ActivityTypes.h>
#include <stealth/StealthTypes.h>

namespace Coop
{
class HostStealth
{
  public:
    explicit HostStealth(Session& aSession) : m_out(aSession)
    {
    }
    void ExposureOf(PlayerId aFrom, const Exposure& aReport, const ActorFacts& aActor, uint64_t aTick);
    void Light(PlayerId aFrom, ActorLife aBody, const ActorFacts& aActor, uint64_t aTick, int32_t aLight);
    void Report(PlayerId aGuest, ActorLife aBody, const std::optional<Detection>& aSeen);
    void Retire(ActorLife aBody);
    [[nodiscard]] const Exposures& Players() const
    {
        return m_players;
    }

  private:
    HostOutput m_out;
    Exposures m_players;
    std::map<SubjectId, uint64_t> m_lightTicks;
    std::map<SubjectId, EyeReading> m_sent;
};
} // namespace Coop
