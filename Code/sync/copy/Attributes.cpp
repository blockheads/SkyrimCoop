#include <Messages/CopyMessages.h>
#include <algorithm>
#include <copy/Copies.h>
#include <copy/rules/Attributes.h>
#include <core/Lookup.h>
#include <core/Session.h>
#include <utility>

namespace Coop
{
void Copies::ReadValues()
{
    const auto changed = m_pPort->ChangedValues();
    for (const auto& [id, mask] : changed.copies)
    {
        auto* row = Find(m_view.actors, id);
        if (!row || !PresentHere(m_view.here, row->record))
            continue;
        if (InvalidatesTraining(row->record.player, mask))
            ++row->skillRevision;
        if (auto* copy = Find(m_values, id))
            copy->pending |= mask & SharedValues(row->record.player);
    }
    if (changed.local.empty() && m_reads.empty())
        return;

    for (const auto& source : m_sources)
    {
        if (!ReportsActor(m_view, source))
            continue;
        const auto id = source.body.actor;
        const auto read = NextValueRead(Find(m_reads, id), Find(changed.local, ReportedForm(source)),
                                        m_view.actors.at(id).record.player);
        if (!read)
            continue;
        if (auto values = m_pPort->ReadValues(source, read->mask, read->skipDefaults))
        {
            m_reads.erase(id);
            if (!values->empty())
                m_session.Send(MessageFrom<RequestAttributes>({source.body, std::move(*values)}));
        }
        else
            m_reads[id] = *read;
    }
}

void Copies::ShowValues(std::span<const ActorLife> aPaired)
{
    for (auto& [id, copy] : m_values)
    {
        const auto* row = Find(m_view.actors, id);
        const auto work = DecideValueWork(row, copy, aPaired);
        copy.pending = work.pending;
        if (work.write && row && row->binding &&
            m_pPort->WriteValues(PlaybackActor(*row->binding), copy.all, copy.pending))
        {
            copy.installed = row->binding;
            copy.pending.reset();
        }
    }
}
} // namespace Coop
