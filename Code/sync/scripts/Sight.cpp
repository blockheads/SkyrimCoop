#include <Messages/StoryCallMessages.h>
#include <scripts/Scripts.h>
#include <scripts/rules/Sight.h>

namespace Coop
{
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
            return !RetainWatch(row.second, aView.local, aNow);
        });
        for (auto& [_, watch] : m_watches)
        {
            if (!watch.Sample(aNow))
                continue;
            const auto plan = ReadSightTarget(aView, watch.check.target);
            const auto answer = plan.read ? m_port->See(watch.check.target, plan.binding) : std::optional{false};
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
