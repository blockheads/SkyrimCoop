#include <Messages/ObjectMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <world/HostObjects.h>
#include <world/rules/Variables.h>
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
    if (ScanWorldVisuals(m_initial, !m_joining.empty()))
    {
        decltype(m_playing) active;
        for (auto seen : aPort.Playing())
        {
            const auto* known = Find(m_playing, key(seen));
            const auto retained = RetainedVisual(std::move(seen), m_initial, known, m_visuals);
            if (!retained)
                continue;
            const auto& cue = *retained;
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
    for (auto& event : m_visuals)
    {
        const auto* known = Find(m_playing, key(event));
        const auto cue = AttributeVisual(std::move(event), aLocal, known);
        const auto visual = DescribeVisual(cue, target(cue.target), target(cue.facing), false);
        if (!visual)
            continue;
        const auto delivery = DeliverVisual(*visual, !m_joining.empty());
        if (delivery.erase)
            m_playing.erase(key(cue));
        else if (delivery.remember)
            m_playing[key(cue)] = cue;
        const auto message = MessageFrom<NotifyWorldVisual>(*visual);
        if (!delivery.liveOnly)
            m_out.Broadcast(message, m_here);
        else
            for (const auto& [_, player] : m_players)
                if (SendWorldChange(m_here, player.second, m_joining.contains(player.second)))
                    m_out.SendTo(player.second, message);
    }
    m_visuals.clear();
}
} // namespace Coop
