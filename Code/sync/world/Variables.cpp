#include <core/Lookup.h>
#include <world/WorldObjects.h>

namespace Coop
{
void WorldObjects::Variables()
{
    // Repair a guest-local write even when the host has never edited this global. A delivered
    // change from the host may already have arrived ahead of the first presentation.
    if (m_initial)
        for (const auto& value : m_port->Variables())
            if (value.Shared() && !m_personal.contains(value.form))
                m_globals.try_emplace(value.form, value.value);

    for (const auto form : m_written)
    {
        if (!form || m_personal.contains(form))
            continue;
        const auto local = m_port->Variable(form);
        const auto* wanted = Find(m_globals, form);
        if (local && local->Shared() && wanted && local->Changed(*wanted))
            m_port->SetVariable(form, *wanted);
    }
    m_written.clear();
}
} // namespace Coop
