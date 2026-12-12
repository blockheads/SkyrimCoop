#include <Messages/StealthMessages.h>
#include <core/Lookup.h>
#include <stealth/HostStealth.h>
#include <stealth/rules/Detection.h>

namespace Coop
{
void HostStealth::ExposureOf(PlayerId aFrom, const Exposure& aReport, const ActorFacts& aActor, uint64_t aTick)
{
    if (!AcceptExposure(aFrom, aReport, aActor))
        return;
    auto& current = m_players[aReport.body.actor];
    auto& last = m_lightTicks[aReport.body.actor];
    // A newer movement sample can arrive first. Its light stands, the reliable noise still applies.
    const bool newer = current.body == aReport.body && last > aTick;
    const auto light = current.light;
    current = aReport;
    if (newer)
        current.light = light;
    else
        last = aTick;
}

void HostStealth::Light(PlayerId aFrom, ActorLife aBody, const ActorFacts& aActor, uint64_t aTick, int32_t aLight)
{
    auto* current = Find(m_players, aBody.actor);
    if (!current || current->body != aBody || !AcceptExposure(aFrom, *current, aActor))
        return;
    auto& last = m_lightTicks[aBody.actor];
    if (aTick <= last)
        return;
    last = aTick;
    current->light = aLight;
}

void HostStealth::Report(PlayerId aGuest, ActorLife aBody, const std::optional<Detection>& aSeen)
{
    const auto* sent = Find(m_sent, aBody.actor);
    if (!aSeen && !sent)
        return;
    auto eye = aSeen ? ReadEye(aBody, *aSeen) : EyeReading{.body = aBody};
    if (sent && !EyeChanged(*sent, eye))
        return;
    m_out.SendTo(aGuest, MessageFrom<NotifyStealthEye>(eye));
    m_sent[aBody.actor] = std::move(eye);
}

void HostStealth::Retire(ActorLife aBody)
{
    if (const auto* sent = Find(m_sent, aBody.actor); sent && sent->body == aBody)
        m_sent.erase(aBody.actor);
    if (const auto* player = Find(m_players, aBody.actor); player && player->body == aBody)
    {
        m_players.erase(aBody.actor);
        m_lightTicks.erase(aBody.actor);
    }
}
} // namespace Coop
