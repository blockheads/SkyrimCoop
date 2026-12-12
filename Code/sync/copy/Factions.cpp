#include <Messages/CopyMessages.h>
#include <algorithm>
#include <copy/Copies.h>
#include <core/Lookup.h>
#include <core/Session.h>
#include <utility>

namespace Coop
{
void Copies::SyncFactions(std::span<const ActorLife> aPaired)
{
    const auto changed = m_pPort->ChangedFactions();
    for (const auto& source : m_sources)
    {
        if (!source.handle && source.body != m_view.local)
            continue;
        const auto id = source.body.actor;
        const auto* last = Find(m_sentFactions, id);
        if (last && last->body == source.body && !changed.contains(source.handle ? source.form : 0x14u))
            continue;
        const auto* row = Find(m_view.actors, id);
        if (!MatchesLife(row, source.body) || row->record.owner != m_view.here)
            continue;
        auto ranks = m_pPort->ReadFactions(source);
        if (!ranks)
        {
            m_sentFactions.erase(id); // Retry on a resolved source.
            continue;
        }
        if (!last || last->body != source.body || last->ranks != *ranks)
        {
            auto& report = m_sentFactions[id];
            report = {source.body, std::move(*ranks)};
            m_session.Send(MessageFrom<RequestActorFactions>(report));
        }
    }
    for (auto& [id, membership] : m_factions)
    {
        const auto* row = Find(m_view.actors, id);
        if (!row || !row->binding)
            continue;
        const auto& key = *row->binding;
        if (changed.contains(key.form))
            membership.installed.reset();
        if (membership.installed == key || !row->ready || std::ranges::find(aPaired, key.body) != aPaired.end())
            continue;
        const PlaybackActor actor(key);
        if (const auto seen = m_pPort->ReadFactions(actor))
        {
            const auto edits = ReconcileFactions(*seen, membership.ranks);
            if (edits.empty() || m_pPort->SetFactions(actor, edits))
                membership.installed = key;
        }
    }
}
} // namespace Coop
