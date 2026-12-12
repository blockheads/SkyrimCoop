#include <Messages/StealthMessages.h>
#include <core/Lookup.h>
#include <stealth/HostStealth.h>
#include <stealth/rules/Detection.h>

namespace Coop
{
void HostStealth::ExposureOf(PlayerId aFrom, const Exposure& aReport, const ActorFacts& aActor)
{
    if (AcceptExposure(aFrom, aReport, aActor))
        m_players[aReport.body.actor] = aReport;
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
        m_players.erase(aBody.actor);
}
} // namespace Coop
