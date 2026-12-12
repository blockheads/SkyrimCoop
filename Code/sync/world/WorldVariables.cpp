#include <Messages/WorldMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <world/HostObjects.h>
#include <world/WorldObjects.h>

namespace Coop
{
namespace
{
void Send(const std::map<uint32_t, float>& aValues, const auto& aSend)
{
    NotifyGlobals batch;
    for (const auto& [form, value] : aValues)
    {
        // The checked load order is identical, including the full low 24 bits of a light form.
        batch.Values.push_back({GameId{form >> 24, form & 0xffffff}, value});
        if (batch.Values.size() == 512)
        {
            aSend(batch);
            batch.Values.clear();
        }
    }
    if (!batch.Values.empty())
        aSend(batch);
}
} // namespace

void HostObjects::Variables(WorldPort& aPort)
{
    if (m_initial)
        for (const auto& value : aPort.Variables())
            if (value.Shared() && !m_personal.contains(value.form))
                m_globals[value.form] = value.value;

    std::map<uint32_t, float> changes;
    for (const auto form : m_written)
    {
        if (m_personal.contains(form))
            continue;
        const auto value = aPort.Variable(form);
        const auto* old = Find(m_globals, form);
        if (!value || !value->Shared() || (old && !value->Changed(*old)))
            continue;
        m_globals[form] = value->value;
        changes[form] = value->value;
    }
    m_written.clear();
    // Present runs after activation. A newcomer gets today's values, including this frame's edits, once.
    if (!m_joining.empty())
        Send(m_globals, [&](const auto& batch) {
            for (const auto player : m_joining)
                m_out.SendTo(player, batch);
        });
    Send(changes, [&](const auto& batch) {
        if (m_joining.empty())
            return m_out.Broadcast(batch, m_here);
        for (const auto& [_, player] : m_players)
            if (player.second != m_here && std::ranges::find(m_joining, player.second) == m_joining.end())
                m_out.SendTo(player.second, batch);
    });
}

void WorldObjects::Variables()
{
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
