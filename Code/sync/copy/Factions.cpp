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
        const auto id = source.body.actor;
        const auto* last = Find(m_sentFactions, id);
        if (!ReportsActor(m_view, source) ||
            !ReadsFactions(last, source.body, changed.contains(ReportedForm(source))))
            continue;
        auto ranks = m_pPort->ReadFactions(source);
        if (!ranks)
        {
            m_sentFactions.erase(id); // Retry on a resolved source.
            continue;
        }
        ActorFactions report{source.body, std::move(*ranks)};
        if (SendsFactions(last, report))
        {
            m_session.Send(MessageFrom<RequestActorFactions>(report));
            m_sentFactions[id] = std::move(report);
        }
    }
    for (auto& [id, membership] : m_factions)
    {
        const auto* row = Find(m_view.actors, id);
        const auto work = DecideFactionWork(row, membership.installed, changed, aPaired);
        if (work.forget)
            membership.installed.reset();
        if (!work.write || !row || !row->binding)
            continue;
        const auto& key = *row->binding;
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
