#include <Messages/CopyMessages.h>
#include <Messages/DeathMessages.h>
#include <Messages/PartyToolsMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <death/DeathCallbacks.h>
#include <death/Deaths.h>
#include <death/rules/Casters.h>
#include <death/rules/CriticalStage.h>
#include <death/rules/Life.h>
#include <death/rules/Presentation.h>
#include <death/rules/Recovery.h>
#include <death/rules/Spectating.h>
#include <utility>

namespace Coop
{
bool DeathCallbacks::WeighsRagdoll(bool aPlayer, bool aDead)
{
    return Coop::WeighsRagdoll(aPlayer, aDead);
}

bool DeathCallbacks::HidesMarkedBody(std::optional<bool> aDead)
{
    return CriticalStage::HidesMarkedBody(aDead);
}

CasterRecovery DeathCallbacks::Caster(bool aCommands, bool aDead, std::optional<bool> aStillDead)
{
    return RecoverCaster(aCommands, aDead, aStillDead);
}

bool DeathCallbacks::KeepsProcess(bool aCommands)
{
    return DecideRevival(aCommands) == Revival::KeepProcess;
}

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
        m_restoring = false;
        m_returning = m_port && ReturnsTo(m_down, aView.local, *next);
        m_status = {*next, RecoveryStage::Counting};
        if (!m_returning)
            m_down = false;
    }
    if (const auto* fall = MessageAs<NotifyPlayerFall>(aNotice); fall && fall->body != aView.local)
    {
        if (const auto live = WitnessedFall(fall->body, Find(aView.actors, fall->body.actor)))
            m_corpses.try_emplace(fall->body.actor, Corpse{fall->body, live});
    }
    if (const auto* row = MessageAs<NotifyActorRecord>(aNotice); row && RecordsCorpse(aView.here, *row))
    {
        const auto body = row->actor.body;
        m_corpses.try_emplace(body.actor, Corpse{body, WitnessedKill(*row, Find(aView.actors, body.actor))});
    }
    // A return retires a life too. Only a departure ends the host's commanded actors.
    if (const auto* member = MessageAs<NotifyPartyMember>(aNotice);
        m_port && aView.here == aView.host && member && !member->profile)
    {
        if (const auto held = m_casters.extract(member->player))
            m_dismiss.push_back(held.mapped());
        else if (const auto caster = DepartingCaster(aView, member->player))
            m_dismiss.push_back(*caster);
    }
    if (const auto* body = MessageAs<NotifyRetireActor>(aNotice))
    {
        if (const auto* corpse = Find(m_corpses, body->actor); corpse && corpse->body == *body)
            m_corpses.erase(body->actor);
    }
}

void Deaths::RestoreDeath(GameLoop, ActorLife aLocal)
{
    m_down = m_restoring = true;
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
    if (!m_port)
        return;
    const auto* row = Find(aView.actors, aNext.actor);
    const bool commands = row && row->binding && m_port->Commands(*row->binding);
    if (const auto caster = RetainCaster(aView, aPlayer, aNext, row, commands))
        m_casters.emplace(aPlayer, *caster);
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
        const auto step = FollowCaster(player, caster, row);
        if (step == CasterStep::Return)
            m_port->ReturnCaster(caster, row->record.actor.body);
        return step != CasterStep::Keep;
    });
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
    if (m_restoring)
        m_restoring = NeedsNativeDeath(stage) && !m_port->RestoreDeath();
    switch (DecideBody(stage, m_down, m_returning, m_ragdoll))
    {
    case BodyStep::Report: {
        m_down = true;
        m_status = {aView.local, RecoveryStage::Counting};
        const auto killer = FallKiller(m_seen->killer, m_controls->Killer());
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
            m_down = m_returning = m_ragdoll = false;
            Release(false);
        }
        break;
    case BodyStep::None:
        break;
    }
    switch (DisplayBody({stage, m_down, m_returning, m_held, m_hidden, m_controls->Ash()}))
    {
    case BodyDisplay::Keep:
        break;
    case BodyDisplay::Hold:
        Hold();
        break;
    case BodyDisplay::Hide:
        Hold();
        m_hidden = true;
        m_port->HideBody(true);
        break;
    case BodyDisplay::Release:
        Release(false);
        break;
    case BodyDisplay::Show:
        if (m_controls->ClearAsh())
            m_port->HideBody(false);
        break;
    }
    return false;
}

void Deaths::Cycle(int aDirection)
{
    if (m_shown)
        m_cycle = aDirection;
}

void Deaths::Watch(const CopyView& aView, const DeathObservation& aSeen, bool aSceneCamera)
{
    const auto direction = std::exchange(m_cycle, 0);
    const bool story = StoryHoldsView(aSeen.storyCamera, aSceneCamera, m_controls->Held(m_port->MovementControl()));
    if (!CanWatch(aSeen.stage, m_status.stage, story))
        return ClearWatch(false);
    // A player may have changed models since the last frame. Only resolve distances on a new choice.
    if (KeepsWatching(m_shown, m_shown ? Find(aView.actors, m_shown->body.actor) : nullptr, direction))
        return m_port->KeepOutside();
    std::vector<Survivor> standing;
    std::map<PlayerId, ActorKey> targets;
    for (const auto& [id, row] : aView.actors)
        if (const auto target = Watchable(row, aView.here))
        {
            targets.emplace(row.record.owner, *target);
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
        const bool paired = std::ranges::find(aPaired, corpse.body) != aPaired.end();
        const auto step = ShowCorpse(corpse.body, corpse.live, corpse.shown, row, paired);
        if (step != CorpseStep::Wait && row && row->binding &&
            m_port->ShowDeath(*row->binding, step == CorpseStep::Play))
        {
            corpse.shown = row->binding->registration;
            corpse.live.reset();
        }
    }
    if (m_down && !m_returning)
        Watch(aView, *m_seen, aSceneCamera);
}

void Deaths::Leave(GameLoop, const CopyView& aView)
{
    if (!m_started)
        return;
    m_port->Dismiss(nullptr);
    for (const auto& key : AbandonedCasters(aView, m_dismiss, m_casters))
        m_port->Dismiss(&key);
    m_dismiss.clear();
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
