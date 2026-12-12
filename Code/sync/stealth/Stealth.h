#pragma once
#include <copy/CopyTypes.h>
#include <core/GameLoop.h>
#include <core/Session.h>
#include <stealth/StealthPort.h>

namespace Coop
{
class HostStealth;
class Stealth
{
  public:
    Stealth(Session& aSession, StealthPort* apPort) : m_session(aSession), m_port(apPort)
    {
    }
    void OnNotice(GameLoop, const NotifyMessage& aNotice, ActorLife aLocal);
    void BetweenFrames(GameLoop, const CopyView& aActors, HostStealth* apHost, uint64_t aNow);
    void Shutdown(GameLoop);

  private:
    Session& m_session;
    StealthPort* m_port;
    StealthCallbacks m_input;
    std::optional<Exposure> m_sent;
    std::optional<EyeReading> m_eye;
    uint64_t m_next{}, m_nextWake{};
};
} // namespace Coop
