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
    auto& tick = m_lightTicks[aReport.body.actor];
    const auto next = MergeExposure(Find(m_players, aReport.body.actor), tick, aReport, aTick);
    m_players[aReport.body.actor] = next.exposure;
    tick = next.lightTick;
}

void HostStealth::Light(PlayerId aFrom, ActorLife aBody, const ActorFacts& aActor, uint64_t aTick, int32_t aLight)
{
    auto* current = Find(m_players, aBody.actor);
    const auto* tick = Find(m_lightTicks, aBody.actor);
    if (!TakesLight(aFrom, aBody, current, aActor, tick ? *tick : 0, aTick))
        return;
    m_lightTicks[aBody.actor] = aTick;
    current->light = aLight;
}

void HostStealth::Report(PlayerId aGuest, ActorLife aBody, const std::optional<Detection>& aSeen)
{
    auto eye = EyeNotice(aBody, aSeen, Find(m_sent, aBody.actor));
    if (!eye)
        return;
    m_out.SendTo(aGuest, MessageFrom<NotifyStealthEye>(*eye));
    m_sent[aBody.actor] = std::move(*eye);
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
