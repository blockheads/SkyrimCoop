#include <Messages/StealthMessages.h>
#include <stealth/HostStealth.h>
#include <stealth/Stealth.h>
#include <stealth/rules/Detection.h>

namespace Coop
{
bool StealthCallbacks::HidePass(bool aCopy, bool aPlayer, bool aTargetPlayer, bool aLocalTarget)
{
    return HideDetection(aCopy, aPlayer, aTargetPlayer, aLocalTarget);
}

DetectionPass StealthCallbacks::Pass(bool aHidden, DetectionPass aValue)
{
    return InstallPass(aHidden, aValue);
}

bool StealthCallbacks::AcceptNoise(bool aPlayerCopy)
{
    return Coop::AcceptNoise(aPlayerCopy);
}

StrikeCheck StealthCallbacks::Strike(bool aOwnBlow, bool aNpc, bool aGuest)
{
    return CheckStrike(aOwnBlow, aNpc, aGuest);
}

int32_t StealthCallbacks::StrikeLevel(const EyeReading& aEye, ActorLife aVictim)
{
    return StrikeDetection(aEye, aVictim);
}

void Stealth::OnNotice(GameLoop, const NotifyMessage& aNotice, ActorLife aLocal)
{
    if (m_eye && m_eye->body != aLocal)
        m_eye.reset();
    if (const auto* eye = MessageAs<NotifyStealthEye>(aNotice); eye && eye->body == aLocal)
        m_eye = *eye;
}

void Stealth::BetweenFrames(GameLoop, const CopyView& aActors, HostStealth* apHost, uint64_t aNow)
{
    if (!m_port || !m_session.AcceptingInput())
        return;
    static const Exposures empty;
    m_port->Publish(m_input, aActors.local, !apHost, m_eye, apHost ? apHost->Players() : empty);
    // One wave of jobs can span several frames. Coalesce wakes without losing the last one.
    if (aNow < m_nextWake)
        return;
    const bool changed = apHost && m_port->Changed();
    if (!changed && aNow < m_next)
        return;
    m_nextWake = aNow + 33;
    m_next = aNow + 100;
    if (!apHost)
    {
        if (auto player = m_port->Read(aActors.local); player && player != m_sent)
        {
            m_session.Send(MessageFrom<RequestExposure>(*player));
            m_sent = player;
        }
        return;
    }
    // 37758 queues the next request as the previous reading ages, even for a stationary player.
    for (const auto& [id, row] : aActors.actors)
    {
        const auto& record = row.record;
        if (!record.player || record.owner == aActors.here)
            continue;
        const auto body = record.actor.body;
        apHost->Report(record.owner, body, record.actor.state.dead ? std::nullopt : m_port->Inspect(body));
    }
}

void Stealth::Shutdown(GameLoop)
{
    if (m_port)
        m_port->Clear(m_input);
}
} // namespace Coop
