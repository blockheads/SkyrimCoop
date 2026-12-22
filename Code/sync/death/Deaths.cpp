#include <Messages/CopyMessages.h>
#include <Messages/DeathMessages.h>
#include <Messages/PartyToolsMessages.h>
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
        if (m_fall == FallStage::None || (m_fall == FallStage::Landed && notice->stage != RecoveryStage::Returning))
            m_fall = FallStage::Down;
    }
    if (const auto* next = MessageAs<NotifyPlayerLife>(aNotice); next && *next != aView.local)
    {
        m_restoring = false;
        const bool returning = m_port && m_fall != FallStage::None && NextLife(aView.local) == *next;
        m_fall = returning ? FallStage::Returning : FallStage::None;
        m_status = {*next, RecoveryStage::Counting};
    }
    if (const auto* fall = MessageAs<NotifyPlayerFall>(aNotice); fall && fall->body != aView.local)
    {
        // Only the actor present at the event may perform it. A later model starts as a corpse.
        const auto* row = Find(aView.actors, fall->body.actor);
        if (row && row->record.actor.body == fall->body && row->record.player && row->binding)
            m_corpses.try_emplace(fall->body.actor, Corpse{fall->body, row->binding});
    }
    if (const auto* row = MessageAs<NotifyActorRecord>(aNotice);
        row && row->owner != aView.here && row->actor.state.dead)
    {
        // NPCs have no separate player fall. A live registration sees the kill once,
        // even when there was no player killer. An arrival just inherits the corpse.
        const auto body = row->actor.body;
        const auto* current = Find(aView.actors, body.actor);
        Corpse corpse{body};
        if (!row->player && current && current->binding && current->binding->body == body)
            corpse.live = current->binding;
        m_corpses.try_emplace(body.actor, corpse);
    }
    // A return retires a life too. Only a departure ends the host's commanded actors.
    if (const auto* member = MessageAs<NotifyPartyMember>(aNotice);
        m_port && aView.here == aView.host && member && !member->profile)
    {
        if (const auto held = m_casters.extract(member->player))
            m_dismiss.push_back(held.mapped());
        else
            for (const auto& [id, row] : aView.actors)
                if (row.record.player && row.record.owner == member->player && row.binding &&
                    row.binding->body == row.record.actor.body)
                    m_dismiss.push_back(*row.binding);
    }
    if (const auto* body = MessageAs<NotifyRetireActor>(aNotice))
    {
        if (const auto* corpse = Find(m_corpses, body->actor); corpse && corpse->body == *body)
            m_corpses.erase(body->actor);
    }
}

void Deaths::RestoreDeath(GameLoop, ActorLife aLocal)
{
    m_fall = FallStage::Down;
    m_restoring = true;
    m_status = {aLocal, RecoveryStage::Counting};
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
    m_hidden = false;
    if (m_controls->ClearAsh() && !aReplaced)
        m_port->HideBody(false);
    if (std::exchange(m_held, false))
    {
        const auto flags = m_controls->Release();
        if (!aReplaced && flags)
            m_port->Toggle(flags, true);
    }
}

// Only the host owns the commanded NPCs. Keep their caster handle until the guest's new
// life has actually arrived. A seat or form number alone cannot authorize reusing a body.
void Deaths::AwaitCaster(GameLoop, const CopyView& aView, PlayerId aPlayer, ActorLife aNext)
{
    if (!m_port || aView.here != aView.host || aPlayer == aView.here)
        return;
    const auto* row = Find(aView.actors, aNext.actor);
    if (row && row->record.player && row->record.owner == aPlayer && row->binding &&
        row->binding->body == row->record.actor.body && NextLife(row->binding->body) == aNext &&
        m_port->Commands(*row->binding))
        m_casters.emplace(aPlayer, *row->binding);
}

std::vector<ActorLife> Deaths::Retained(GameLoop) const
{
    std::vector<ActorLife> held;
    held.reserve(m_casters.size());
    for (const auto& [player, caster] : m_casters)
        held.push_back(caster.body);
    return held;
}

void Deaths::ReturnCasters(const CopyView& aView)
{
    std::erase_if(m_casters, [&](const auto& aHeld) {
        const auto& [player, caster] = aHeld;
        const auto* row = Find(aView.actors, caster.body.actor);
        if (!row || row->record.actor.body == caster.body)
            return false;
        if (row->record.player && row->record.owner == player && NextLife(caster.body) == row->record.actor.body)
            m_port->ReturnCaster(caster, row->record.actor.body);
        return true;
    });
}

void Deaths::Landed(GameLoop, const Journey& aTrip)
{
    // The host's return order lands here: stand up in this update (DecideBody).
    if (m_fall == FallStage::Down && aTrip.order == TravelOrder::Recall && m_status.stage == RecoveryStage::Returning)
        m_fall = FallStage::Landed;
}

bool Deaths::Observe(GameLoop, const CopyView& aView)
{
    if (!m_port || !m_session.AcceptingInput())
        return !m_session.AcceptingInput();
    if (!std::exchange(m_started, true))
        m_port->HoldReload(true);
    for (const auto& key : std::exchange(m_dismiss, {}))
        m_port->Dismiss(&key);
    ReturnCasters(aView);
    m_seen = m_port->Observe();
    if (!m_seen || m_seen->paused)
        return true;
    const auto stage = m_seen->stage;
    if (m_restoring && (stage != LifeStage::Alive || m_port->RestoreDeath()))
        m_restoring = false;
    switch (DecideBody(stage, m_fall, m_ragdoll))
    {
    case BodyStep::Report: {
        m_fall = FallStage::Down;
        m_status = {aView.local, RecoveryStage::Counting};
        const auto killer = m_seen->killer != ActorLife{} ? m_seen->killer : m_controls->Killer();
        m_session.Send(MessageFrom<RequestPlayerFall>({aView.local, killer}));
        break;
    }
    case BodyStep::Revive:
        ClearWatch(false);
        if (m_port->Revive())
            m_ragdoll = true;
        break;
    case BodyStep::RemoveRagdoll:
        if (m_port->RemoveRagdoll())
        {
            m_fall = FallStage::None;
            m_ragdoll = false;
            Release(false);
        }
        break;
    case BodyStep::None:
        break;
    }
    if (m_fall != FallStage::None)
    {
        Hold();
        if (stage == LifeStage::Dead && m_fall != FallStage::Returning && m_controls->Ash() && !std::exchange(m_hidden, true))
            m_port->HideBody(true);
    }
    else if (m_held)
        Release(false);
    else if (stage == LifeStage::Alive && m_controls->ClearAsh())
        m_port->HideBody(false);
    return false;
}

void Deaths::Cycle(int aDirection)
{
    if (m_shown)
        m_cycle = aDirection;
}

void Deaths::Watch(const CopyView& aView, const DeathObservation& aSeen)
{
    const auto direction = std::exchange(m_cycle, 0);
    const bool story = aSeen.storyCamera || m_controls->Held(m_port->MovementControl());
    if (!CanWatch(aSeen.stage, m_status.stage, story))
        return ClearWatch(false);
    // A player may have changed models since the last frame. Only resolve distances on a new choice.
    if (!direction && m_shown)
    {
        const auto* row = Find(aView.actors, m_shown->body.actor);
        if (row && !row->record.actor.state.dead && row->binding == m_shown)
            return m_port->KeepOutside();
    }
    std::vector<Survivor> standing;
    std::map<PlayerId, ActorKey> targets;
    for (const auto& [id, row] : aView.actors)
        if (row.record.player && row.record.owner != aView.here && !row.record.actor.state.dead && row.binding &&
            row.binding->model && row.binding->body == row.record.actor.body)
        {
            targets.emplace(row.record.owner, *row.binding);
            standing.push_back({row.record.owner});
        }
    PlayerId first{};
    if (!standing.empty() && !targets.contains(m_watching))
    {
        for (auto& choice : standing)
            choice.place = m_port->Position(&targets.at(choice.player));
        first = ChooseSurvivor(aView.host, m_port->Position(nullptr), standing);
    }
    m_watching = WatchSurvivor(standing, m_watching, first, direction);
    if (!targets.contains(m_watching))
        return ClearWatch(false);
    const auto& key = targets.at(m_watching);
    if (m_shown == key)
        return m_port->KeepOutside();
    ClearWatch(false);
    if (m_port->Watch(key))
        m_shown = key;
}

void Deaths::Present(GameLoop, const CopyView& aView, std::span<const ActorLife> aPaired, bool aSceneCamera)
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
    if (m_fall == FallStage::Down || m_fall == FallStage::Landed)
    {
        auto seen = *m_seen;
        seen.storyCamera |= aSceneCamera;
        Watch(aView, seen);
    }
}

void Deaths::Leave(GameLoop, const CopyView& aView)
{
    if (!m_started)
        return;
    m_port->Dismiss(nullptr);
    if (aView.here != aView.host)
        return;
    for (const auto& key : std::exchange(m_dismiss, {}))
        m_port->Dismiss(&key);
    for (const auto& [player, caster] : m_casters)
        m_port->Dismiss(&caster);
    for (const auto& [id, row] : aView.actors)
        if (row.record.player && row.binding && row.binding->body == row.record.actor.body &&
            !m_casters.contains(row.record.owner))
            m_port->Dismiss(&*row.binding);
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
