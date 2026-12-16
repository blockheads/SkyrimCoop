#include <Messages/StoryCallMessages.h>
#include <scripts/Scripts.h>
#include <scripts/rules/Sight.h>

namespace Coop
{
namespace
{
std::optional<bool> Observe(ScriptPort& aPort, const CopyView& aView, SightTarget aTarget)
{
    if (aTarget.placed || aTarget.body == aView.local)
        return aPort.See(aTarget, {});
    // Equipment can be pending on a visible model. The native read checks the model itself.
    const auto it = aView.actors.find(aTarget.body.actor);
    if (it == aView.actors.end() || it->second.record.actor.body != aTarget.body || !it->second.binding ||
        it->second.binding->body != aTarget.body)
        return false;
    return aPort.See(aTarget, it->second.binding);
}
} // namespace

void Scripts::Sight(GameLoop, const CopyView& aView, uint64_t aNow)
{
    if (!m_session.AcceptingInput() || !m_port)
    {
        m_watches.clear();
        return;
    }
    if (aView.here != aView.host)
    {
        std::erase_if(m_watches, [&](const auto& row) {
            const auto& watch = row.second;
            return watch.check.viewer != aView.local || (watch.sampled && SightIdle(aNow, watch.renewed));
        });
        for (auto& [_, watch] : m_watches)
        {
            if (!watch.Sample(aNow))
                continue;
            const auto answer = Observe(*m_port, aView, watch.check.target);
            if (const auto report = watch.Changed(aNow, answer))
                m_session.Send(MessageFrom<RequestReportSight>(*report));
        }
        return;
    }

    const auto work = m_input->sight.Refresh(*m_input->View(), aNow);
    for (const auto& request : work.requests)
        HostOutput(m_session).SendTo(request.player, MessageFrom<NotifyCheckSight>(request.check));
    for (const auto& result : work.results)
        m_port->Resume(result.stack, result.sees);
}
} // namespace Coop
