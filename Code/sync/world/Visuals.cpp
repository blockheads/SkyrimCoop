#include <core/Lookup.h>
#include <vector>
#include <world/WorldObjects.h>
#include <world/rules/Visuals.h>

namespace Coop
{
VisualAddress WorldObjects::Address(VisualTarget aTarget, ActorLife aLocal) const
{
    if (aTarget.viewer)
        return {.player = true};
    if (aTarget.body != ActorLife{})
        return aTarget.body == aLocal ? VisualAddress{.player = true} : VisualAddress{aTarget.body};
    if (aTarget.object.birth == ActionId{})
        return {.form = aTarget.object.form};
    const auto* record = Find(m_records, aTarget.object);
    if (!record || !record->address)
        return {};
    return {.form = record->address->form, .handle = record->address->handle};
}

void WorldObjects::Visuals(const CopyView& aView, uint64_t aNow)
{
    if (m_visuals.empty())
        return;
    m_kept.clear();
    for (auto& showing : m_visuals)
    {
        auto& visual = showing.visual;
        const auto body = visual.target.body;
        const auto target = Address(visual.target, aView.local);
        bool ready = target != VisualAddress{};
        bool gone{};
        uint64_t model{};
        if (target.copy != ActorLife{})
        {
            const auto* actor = Find(aView.actors, body.actor);
            gone = aView.retired.contains({body.actor, body.life}) || (actor && actor->record.actor.body != body);
            ready = actor && actor->ready && actor->binding && actor->binding->body == body;
            if (ready)
                model = actor->binding->model;
        }
        if (visual.target.object.birth != ActionId{} && !Find(m_records, visual.target.object))
            gone = true;
        if (m_appeared.contains(target.player ? kPlayerRef : target.form))
        {
            showing.shown = false;
            showing.retry = 0;
        }
        const auto plan = DecideVisual(showing, aNow, gone, ready, model);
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
            if (m_port->Draw(draw, target, Address(visual.facing, aView.local)))
            {
                if (visual.flash)
                    continue;
                showing.shown = true;
                showing.retry = 0;
                showing.model = model;
                visual.snapshot = true; // On a new model, check the existing effect before applying.
            }
            else
                showing.retry = aNow + 250;
        }
        m_kept.push_back(showing);
    }
    m_visuals.swap(m_kept);
}

void WorldObjects::Shutdown(GameLoop, const CopyView& aView, bool aReplaced)
{
    if (m_port && !aReplaced)
        for (const auto& showing : m_visuals)
            if (showing.shown)
            {
                auto stop = showing.visual;
                stop.stop = true;
                const auto target = Address(stop.target, aView.local);
                if (target != VisualAddress{})
                    m_port->Draw(stop, target, {});
            }
    m_visuals.clear();
    m_clears.clear();
}
} // namespace Coop
