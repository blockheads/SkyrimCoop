#include <core/Lookup.h>
#include <vector>
#include <world/WorldObjects.h>
#include <world/rules/Visuals.h>

namespace Coop
{
VisualAddress WorldObjects::Address(VisualTarget aTarget, ActorLife aLocal) const
{
    const auto* record = Find(m_records, aTarget.object);
    return ResolveVisualTarget(aTarget, aLocal, record ? record->address : std::nullopt);
}

void WorldObjects::Visuals(const CopyView& aView, uint64_t aNow)
{
    if (m_visuals.empty())
        return;
    m_kept.clear();
    for (auto& showing : m_visuals)
    {
        const auto target = Address(showing.visual.target, aView.local);
        const auto known = m_records.contains(showing.visual.target.object);
        auto inspection = InspectVisual(std::move(showing), target, aView, known, m_appeared, aNow);
        const auto& plan = inspection.plan;
        const auto& visual = inspection.showing.visual;
        if (plan.step == VisualStep::Forget)
            continue;
        if (plan.step == VisualStep::Stop)
        {
            std::erase_if(m_kept, [&](const auto& previous) { return SameVisual(visual, previous.visual); });
            if (target != VisualAddress{})
                m_port->Draw(visual, target, {});
            continue;
        }
        if (plan.step == VisualStep::Draw)
        {
            auto draw = visual;
            draw.seconds = plan.seconds;
            const bool drawn = m_port->Draw(draw, target, Address(visual.facing, aView.local));
            if (auto kept = AfterDraw(std::move(inspection.showing), drawn, inspection.model, aNow))
                m_kept.push_back(std::move(*kept));
        }
        else
            m_kept.push_back(std::move(inspection.showing));
    }
    m_visuals.swap(m_kept);
}

void WorldObjects::Shutdown(GameLoop, const CopyView& aView, bool aReplaced)
{
    if (m_port)
        for (const auto& showing : m_visuals)
            if (const auto stop = StopOnExit(showing, aReplaced))
            {
                const auto target = Address(stop->target, aView.local);
                if (target != VisualAddress{})
                    m_port->Draw(*stop, target, {});
            }
    m_visuals.clear();
}
} // namespace Coop
