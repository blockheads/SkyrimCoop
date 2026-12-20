#include <Messages/ObjectMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <world/HostObjects.h>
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
    const auto sees = [&](const WorldVisual& visual, PlayerId player) {
        const bool onPlayer = m_players.contains(visual.target.body.actor);
        return std::ranges::any_of(m_players, [&](const auto& row) {
            return row.second.second == player && SeesVisual(visual, onPlayer, row.second.first);
        });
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
                    if (sees(*visual, player))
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
        if (ClearsEffects(*visual))
            m_playing.clear();
        else if (visual->stop)
            m_playing.erase(key(cue));
        else if (!visual->flash)
            m_playing[key(cue)] = cue;
        const auto message = MessageFrom<NotifyWorldVisual>(*visual);
        if (!visual->camera && (!visual->flash || m_joining.empty()))
            m_out.Broadcast(message, m_here);
        else
            for (const auto& [_, player] : m_players)
                if (player.second != m_here && !(visual->flash && m_joining.contains(player.second)) &&
                    sees(*visual, player.second))
                    m_out.SendTo(player.second, message);
    }
    m_visuals.clear();
}
} // namespace Coop
