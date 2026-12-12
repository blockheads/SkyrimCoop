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
    auto changed = m_pPort->ChangedValues();
    if (changed.empty() && m_initial.empty())
        return;

    for (const auto& source : m_sources)
    {
        if (!source.handle && source.body != m_view.local)
            continue;
        const auto id = source.body.actor;
        const auto* row = Find(m_view.actors, id);
        if (!MatchesLife(row, source.body) || row->record.owner != m_view.here)
            continue;
        const auto form = source.handle ? source.form : 0x14u;
        const auto* writes = Find(changed, form);
        const bool initial = m_initial.contains(id);
        if (!initial && !writes)
            continue;
        auto mask = SharedValues(row->record.player);
        if (!initial)
            mask &= *writes;
        if (mask.none())
            continue;
        if (auto values = m_pPort->ReadValues(source, mask))
        {
            m_initial.erase(id);
            if (!values->empty())
                m_session.Send(MessageFrom<RequestAttributes>({source.body, std::move(*values)}));
        }
        else
            m_initial.insert(id);
    }
}

void Copies::ShowValues(std::span<const ActorLife> aPaired)
{
    for (auto& [id, copy] : m_values)
    {
        const auto* row = Find(m_view.actors, id);
        if (!row || !row->binding || !row->ready)
            continue;
        const auto& values = copy.installed == row->binding ? copy.pending : copy.all;
        if (values.empty() || std::ranges::find(aPaired, row->binding->body) != aPaired.end())
            continue;
        if (m_pPort->WriteValues(PlaybackActor(*row->binding), values))
        {
            copy.installed = row->binding;
            copy.pending.clear();
        }
    }
}
} // namespace Coop
