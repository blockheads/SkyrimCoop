#include <Messages/WorldMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <utility>
#include <world/HostObjects.h>
#include <world/WorldObjects.h>
#include <world/rules/Variables.h>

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

void HostObjects::BeastPoints(GameLoop, PlayerId aSender, const ActorFacts& aActor, BeastPointChange aChange)
{
    if (aActor.player && aActor.alive && aActor.owner == aSender && aActor.body == aChange.player &&
        aChange.form && aChange.form < 0xff000000)
        m_beastPoints.push_back(aChange);
}

void HostObjects::Variables(WorldPort& aPort)
{
    // Every guest starts from a host save. Keep each subsequent write, including a return
    // to an earlier value, since a guest may have taken its save between two writes.
    std::map<uint32_t, float> changes;
    for (const auto& change : std::exchange(m_beastPoints, {}))
    {
        const auto pool = aPort.Variable(change.form);
        if (!pool || !pool->beastPoints || !pool->Shared())
            continue;
        if (const auto total = BeastTotal(*pool, change.delta))
            aPort.SetVariable(change.form, *total);
        // Even a refused last-point spend must repair the guest's predicted value.
        m_globals.erase(change.form);
        m_written.insert(change.form);
    }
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
            for (const auto& [player, save] : m_joining)
                m_out.SendTo(player, batch);
        });
    Send(changes, [&](const auto& batch) {
        if (m_joining.empty())
            return m_out.Broadcast(batch, m_here);
        for (const auto& [_, player] : m_players)
            if (player.second != m_here && !m_joining.contains(player.second))
                m_out.SendTo(player.second, batch);
    });
}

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
