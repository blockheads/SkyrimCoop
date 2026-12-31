#include <Messages/CopyMessages.h>
#include <algorithm>
#include <copy/Copies.h>
#include <copy/rules/Attributes.h>
#include <core/Lookup.h>
#include <core/Session.h>
#include <utility>

namespace Coop
{
const Representation* Copies::Owned(const ActorSource& aSource) const
{
    if (!aSource.handle && aSource.body != m_view.local)
        return nullptr;
    const auto* row = Find(m_view.actors, aSource.body.actor);
    return MatchesLife(row, aSource.body) && row->record.owner == m_view.here ? row : nullptr;
}

void Copies::ReadValues()
{
    const auto changed = m_pPort->ChangedValues();
    for (const auto& [id, mask] : changed.copies)
    {
        auto* row = Find(m_view.actors, id);
        if (!row || !PresentHere(m_view.here, row->record))
            continue;
        const auto& shared = SharedValues(row->record.player);
        if (row->record.player && (mask & SharedValues(false) & ~shared).any())
            ++row->skillRevision;
        if (auto* copy = Find(m_values, id))
            copy->pending |= mask & shared;
    }
    if (changed.local.empty() && m_reads.empty())
        return;

    for (const auto& source : m_sources)
    {
        const auto* row = Owned(source);
        if (!row)
            continue;
        const auto id = source.body.actor;
        const auto* writes = Find(changed.local, source.handle ? source.form : kPlayerRef);
        const auto* read = Find(m_reads, id);
        if (!read && !writes)
            continue;
        // Retry just the missed values. A reset to the base is significant after the first sample.
        auto pending = read ? *read : ValueRead{};
        if (writes)
            pending.mask |= *writes & SharedValues(row->record.player);
        if (pending.mask.none())
            continue;
        if (auto values = m_pPort->ReadValues(source, pending.mask, pending.skipDefaults))
        {
            m_reads.erase(id);
            if (!values->empty())
                m_session.Send(MessageFrom<RequestAttributes>({source.body, std::move(*values)}));
        }
        else
            m_reads[id] = pending;
    }
}

void Copies::ShowValues(std::span<const ActorLife> aPaired)
{
    for (auto& [id, copy] : m_values)
    {
        const auto* row = Find(m_view.actors, id);
        if (!row || !row->binding || !row->ready)
            continue;
        if (copy.installed != row->binding)
            copy.pending.set();
        if (copy.pending.none() || std::ranges::find(aPaired, row->binding->body) != aPaired.end())
            continue;
        if (m_pPort->WriteValues(PlaybackActor(*row->binding), copy.all, copy.pending))
        {
            copy.installed = row->binding;
            copy.pending.reset();
        }
    }
}
} // namespace Coop
