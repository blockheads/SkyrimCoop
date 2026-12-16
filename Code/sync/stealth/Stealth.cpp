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

std::optional<MeterReading> StealthCallbacks::Meter(bool aGuest, bool aLocalTarget,
                                                    const std::optional<EyeReading>& aEye)
{
    return ReadMeter(aGuest, aLocalTarget, aEye);
}

bool StealthCallbacks::AsPlayer(bool aNative, CombatSide aSide)
{
    return DetectsAsPlayer(aNative, aSide);
}

bool StealthCallbacks::AsksWitness(const WitnessFacts& aWitness)
{
    return Coop::AsksWitness(aWitness);
}

bool StealthCallbacks::AppliesExposure(ActorLife aBody, ActorLife aLocal, const Exposure* apExposure)
{
    return Coop::AppliesExposure(aBody, aLocal, apExposure);
}

float StealthCallbacks::Sneak(const SneakScale& aScale, float aSkill)
{
    return PlayerSneak(aScale, aSkill);
}

int32_t StealthCallbacks::StrikeLevel(const EyeReading* apEye, ActorLife aVictim)
{
    return StrikeDetection(apEye, aVictim);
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
    const auto next = NextExposure(aNow, m_next);
    if (!next)
        return;
    m_next = *next;
    if (!apHost)
    {
        const auto player = m_port->Read(aActors.local);
        if (!player)
            return;
        const auto sample = SampleExposure(m_seen, *player, {false, m_lightChanged, m_repair}, aNow);
        m_seen = player;
        m_lightChanged = sample.lightChanged;
        m_repair = sample.repair;
        if (sample.send)
            m_session.Send(MessageFrom<RequestExposure>({*player, aNow}));
        return;
    }
    const auto refresh = NextRefresh(aNow, m_refresh);
    m_refresh = refresh.value_or(m_refresh);
    for (const auto& [id, row] : aActors.actors)
    {
        const auto& record = row.record;
        const auto body = record.actor.body;
        switch (DecideEye(record, aActors.here))
        {
        case EyeStep::Skip:
            break;
        case EyeStep::Clear:
            apHost->Report(record.owner, body, {});
            break;
        case EyeStep::Watch:
            // A wave of completed jobs wakes just its player. Reading the change consumes it.
            if (InspectsEye(m_port->Changed(body), refresh.has_value()))
                apHost->Report(record.owner, body, m_port->Inspect(body));
            break;
        }
    }
}

void Stealth::Shutdown(GameLoop)
{
    if (m_port)
        m_port->Clear(m_input);
}
} // namespace Coop
