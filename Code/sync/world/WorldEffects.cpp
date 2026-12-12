#include <Messages/ObjectMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <world/HostObjects.h>
#include <world/WorldObjects.h>
#include <world/rules/Visuals.h>

namespace Coop
{
void HostObjects::Visuals(WorldPort& aPort, ActorLife aLocal, std::span<const ActorSource> aSources)
{
    const auto target = [&](uint32_t handle) -> VisualTarget {
        if (!handle)
            return {};
        const auto anchor = aPort.Anchor(handle);
        const auto* row = Find(m_records, anchor.form);
        const auto id = row ? row->latest.id : ObjectId{anchor.form};
        if (row && id.birth != ActionId{} && row->address.handle != handle)
            return {};
        return NameVisual(anchor, handle, aLocal, aSources, id);
    };
    const auto key = [](const VisualCue& cue) { return std::pair{cue.target, cue.form}; };
    // A load can restore standalone shaders. Later scans are for arrivals only. Never announce a
    // magic adapter's playback as a world script, or replay an old flash to someone arriving.
    if (m_initial || !m_joining.empty())
    {
        decltype(m_playing) active;
        for (auto cue : aPort.Playing())
        {
            const auto* known = Find(m_playing, key(cue));
            if (!m_initial && !known)
                continue;
            if (known)
            {
                cue.camera = known->camera;
                cue.rotate = known->rotate;
                cue.viewer = known->viewer;
            }
            if (std::ranges::any_of(m_visuals, [&](const auto& edit) { return key(edit) == key(cue); }))
                continue;
            if (cue.finished || cue.lifetime == 0.f)
                continue;
            active[key(cue)] = cue;
            if (m_joining.empty())
                continue;
            const auto visual = DescribeVisual(cue, target(cue.target), target(cue.facing), true);
            if (visual)
                for (const auto& [player, save] : m_joining)
                    m_out.SendTo(player, MessageFrom<NotifyWorldVisual>(*visual));
        }
        m_playing.swap(active);
    }
    for (auto cue : m_visuals)
    {
        if (cue.viewer == ActorLife{})
            cue.viewer = aLocal;
        if (cue.stop)
            if (const auto* known = Find(m_playing, key(cue)))
                cue.viewer = known->viewer;
        const auto visual = DescribeVisual(cue, target(cue.target), target(cue.facing), false);
        if (!visual)
            continue;
        if (visual->stop)
            m_playing.erase(key(cue));
        else if (!visual->flash)
            m_playing[key(cue)] = cue;
        const auto message = MessageFrom<NotifyWorldVisual>(*visual);
        if (!visual->flash || m_joining.empty())
            m_out.Broadcast(message, m_here);
        else
            for (const auto& [_, player] : m_players)
                if (player.second != m_here && !m_joining.contains(player.second))
                    m_out.SendTo(player.second, message);
    }
    m_visuals.clear();
}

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
        if (m_appeared.contains(target.player ? 0x14 : target.form))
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
    if (const auto waiting = m_input->CloseMarkers(); waiting && m_port && !aReplaced)
        m_port->Answer(waiting->stack, {});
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
}
} // namespace Coop
