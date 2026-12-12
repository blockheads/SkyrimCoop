#include <Messages/CopyMessages.h>
#include <Messages/DeathMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <death/Deaths.h>
#include <death/rules/Life.h>
#include <death/rules/Recovery.h>
#include <death/rules/Spectating.h>
#include <utility>

namespace Coop
{
void Deaths::OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aView)
{
    if (const auto* notice = MessageAs<NotifyRecovery>(aNotice); notice && notice->body == aView.local)
    {
        if (notice->stage == RecoveryStage::Waiting && !m_session.AcceptingInput())
            m_session.WaitForHostLoad();
        m_status = *notice;
        m_down = true;
    }
    if (const auto* next = MessageAs<NotifyPlayerLife>(aNotice); next && *next != aView.local)
    {
        m_returning = m_port && m_down && NextLife(aView.local) == *next;
        m_status = {*next, RecoveryStage::Counting};
        if (!m_returning)
            m_down = false;
    }
    if (const auto* fall = MessageAs<NotifyPlayerFall>(aNotice); fall && fall->body != aView.local)
    {
        // Only the actor present at the event may perform it. A later model starts as a corpse.
        const auto* row = Find(aView.actors, fall->body.actor);
        if (row && row->record.actor.body == fall->body && row->record.player && row->binding)
            m_corpses.try_emplace(fall->body.actor, Corpse{fall->body, row->binding});
    }
    if (const auto* row = MessageAs<NotifyActorRecord>(aNotice);
        row && row->player && row->owner != aView.here && row->actor.state.dead)
        m_corpses.try_emplace(row->actor.body.actor, Corpse{row->actor.body});
    if (const auto* body = MessageAs<NotifyRetireActor>(aNotice))
        if (const auto* corpse = Find(m_corpses, body->actor); corpse && corpse->body == *body)
            m_corpses.erase(body->actor);
}

void Deaths::Hold()
{
    if (m_held)
        return;
    const auto mask = m_port->DeathControls();
    m_controls->Take(m_port->EnabledControls(), mask);
    m_held = true;
    m_port->Toggle(mask, false);
}

void Deaths::ClearWatch(bool aReplaced)
{
    if (m_shown)
        m_port->ClearWatch(aReplaced);
    m_shown.reset();
}

void Deaths::Release(bool aReplaced)
{
    ClearWatch(aReplaced);
    m_watching = {};
    m_cycle = 0;
    if (std::exchange(m_held, false))
    {
        const auto flags = m_controls->Release();
        if (!aReplaced && flags)
            m_port->Toggle(flags, true);
    }
}

bool Deaths::Observe(GameLoop, ActorLife aLocal)
{
    if (!m_port || !m_session.AcceptingInput())
        return !m_session.AcceptingInput();
    if (!std::exchange(m_started, true))
        m_port->HoldReload(true);
    m_seen = m_port->Observe();
    if (!m_seen || m_seen->paused)
        return true;
    const auto stage = m_seen->stage;
    switch (DecideBody(stage, m_down, m_returning, m_ragdoll))
    {
    case BodyStep::Report:
        m_down = true;
        m_status = {aLocal, RecoveryStage::Counting};
        m_session.Send(MessageFrom<RequestPlayerFall>({aLocal, m_seen->killer}));
        break;
    case BodyStep::Revive:
        ClearWatch(false);
        if (m_port->Revive())
            m_ragdoll = true;
        break;
    case BodyStep::RemoveRagdoll:
        if (m_port->RemoveRagdoll())
        {
            m_down = m_returning = m_ragdoll = false;
            Release(false);
        }
        break;
    case BodyStep::None:
        break;
    }
    if (m_down)
        Hold();
    else if (m_held)
        Release(false);
    return false;
}

void Deaths::Cycle(int aDirection)
{
    if (m_shown)
        m_cycle = aDirection;
}

void Deaths::Watch(const CopyView& aView)
{
    const auto direction = std::exchange(m_cycle, 0);
    const bool story = m_seen->storyCamera || m_controls->Held(m_port->MovementControl());
    if (!CanWatch(m_seen->stage, m_status.stage, story))
        return ClearWatch(false);
    std::vector<Survivor> standing;
    for (const auto& [id, row] : aView.actors)
        if (row.record.player && row.record.owner != aView.here && !row.record.actor.state.dead && row.binding &&
            row.binding->model && row.binding->body == row.record.actor.body)
            standing.push_back({row.record.owner});
    PlayerId first{};
    if (!standing.empty() && std::ranges::find(standing, m_watching, &Survivor::player) == standing.end())
    {
        const auto origin = m_port->Position(nullptr);
        for (auto& choice : standing)
        {
            const auto found = std::ranges::find_if(aView.actors, [&](const auto& aRow) {
                return aRow.second.record.player && aRow.second.record.owner == choice.player;
            });
            choice.place = m_port->Position(&*found->second.binding);
        }
        first = ChooseSurvivor(aView.host, origin, standing);
    }
    m_watching = WatchSurvivor(standing, m_watching, first, direction);
    const auto target = std::ranges::find_if(aView.actors, [&](const auto& aRow) {
        return aRow.second.record.player && aRow.second.record.owner == m_watching;
    });
    if (target == aView.actors.end() || !target->second.binding)
        return ClearWatch(false);
    const auto& key = *target->second.binding;
    if (m_shown == key)
        return m_port->KeepOutside();
    ClearWatch(false);
    if (m_port->Watch(key))
        m_shown = key;
}

void Deaths::Present(GameLoop, const CopyView& aView, std::span<const ActorLife> aPaired)
{
    if (!m_port || !m_seen || m_seen->paused || !m_session.AcceptingInput())
        return;
    for (auto& [id, corpse] : m_corpses)
    {
        const auto* row = Find(aView.actors, id);
        if (!row || !row->record.actor.state.dead || !row->binding || row->binding->body != corpse.body ||
            !row->binding->model || row->binding->registration == corpse.shown ||
            std::ranges::find(aPaired, corpse.body) != aPaired.end())
            continue;
        if (m_port->ShowDeath(*row->binding, corpse.live == row->binding))
        {
            corpse.shown = row->binding->registration;
            corpse.live.reset();
        }
    }
    if (m_down && !m_returning)
        Watch(aView);
}

void Deaths::Shutdown(GameLoop, bool aReplaced)
{
    if (std::exchange(m_started, false))
    {
        Release(aReplaced);
        m_port->HoldReload(false);
    }
}
} // namespace Coop
