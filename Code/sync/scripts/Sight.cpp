#include <Messages/StoryCallMessages.h>
#include <scripts/Scripts.h>
#include <scripts/rules/Sight.h>
#include <utility>

namespace Coop
{
namespace
{
std::optional<bool> Observe(ScriptPort& aPort, const CopyView& aView, SightTarget aTarget)
{
    if (aTarget.placed || aTarget.body == aView.local)
        return aPort.See(aTarget, {});
    const auto it = aView.actors.find(aTarget.body.actor);
    if (it == aView.actors.end() || !it->second.binding || it->second.binding->body != aTarget.body ||
        !it->second.ready)
        return {};
    return aPort.See(aTarget, it->second.binding);
}
} // namespace

void Scripts::Sight(GameLoop, const CopyView& aView, uint64_t aNow)
{
    if (!m_session.AcceptingInput() || !m_port)
        return;
    if (aView.here != aView.host)
    {
        for (const auto& check : std::exchange(m_checks, {}))
        {
            if (!CanCheckSight(check, aView.local))
                continue;
            const auto answer = Observe(*m_port, aView, check.target);
            m_session.Send(MessageFrom<RequestReportSight>(SightReport{check, answer.has_value(), answer.value_or(false)}));
        }
        return;
    }

    const auto work = m_input->sight.Refresh(*m_input->View(), aNow);
    for (const auto& request : work.requests)
        HostOutput(m_session).SendTo(request.player, MessageFrom<NotifyCheckSight>(request.check));
    for (const auto& result : work.results)
        m_port->Resume(result.stack, result.sees);
}

void Scripts::Shutdown(GameLoop, bool aReplaced)
{
    const auto pending = m_input->sight.Close();
    if (!aReplaced && m_port)
        for (const auto& result : pending)
            m_port->Resume(result.stack, result.sees);
}
} // namespace Coop
