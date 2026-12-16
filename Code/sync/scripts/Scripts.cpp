#include <Messages/CharacterSheetMessages.h>
#include <Messages/StoryCallMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <scripts/Scripts.h>
#include <scripts/rules/Dispatch.h>
#include <scripts/rules/Orders.h>
#include <scripts/rules/Placement.h>
#include <scripts/rules/Publication.h>
#include <scripts/rules/Sight.h>
#include <scripts/rules/Waits.h>
#include <utility>

namespace Coop
{
Scripts::Scripts(Session& aSession, PlayerId aHost, ActorLife aLocal, ScriptPort* apPort)
    : m_session(aSession), m_port(apPort),
      m_input(std::make_shared<ScriptCallbacks>(
          ScriptView{aSession.World(), aSession.Local(), aHost, {{aSession.Local(), aLocal}}},
          apPort ? apPort->PersonalQuests(BodyRecord) : std::vector<uint32_t>{}))
{
}

void Scripts::Publish(GameLoop, const CopyView& aView, std::span<const ActorSource> aSources,
                      std::span<const ScriptProfile> aProfiles, uint64_t aVersion, int64_t aGold)
{
    auto plan = PublishScripts(*m_input->View(), aView, aSources, aProfiles, aVersion, aGold, m_port != nullptr);
    if (!plan)
        return;
    if (m_port)
        for (auto& member : plan->view.party)
            if (member.copy && !member.handle)
                member.handle = m_port->Handle(*member.copy);
    m_input->Publish(std::move(plan->view));
    for (const auto& event : plan->events)
        m_port->Hear(event.cause, event.item, event.amount);
}

void Scripts::Submit(GameLoop)
{
    if (m_input->pendingFields && m_session.AcceptingInput())
    {
        m_session.Send(MessageFrom<RequestScriptFields>(*m_input->pendingFields));
        m_input->pendingFields.reset();
    }
    for (const auto& call : m_input->DrainBodies())
    {
        const auto view = m_input->View();
        const auto route = RouteBodyCall(*view, call.body, m_session.AcceptingInput());
        if (route.drop)
            m_input->Dropped(*route.drop);
        else
            HostOutput(m_session).SendTo(route.player, MessageFrom<NotifyBodyCall>(call));
    }
    for (const auto& order : m_input->Drain())
        if (m_session.AcceptingInput())
            m_session.Send(MessageFrom<RequestScriptAction>(order));
}

void Scripts::OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aView)
{
    // A life assignment earlier in this batch is already in Copies. The VM view updates between frames.
    const bool active = m_session.AcceptingInput();
    if (const auto* stat = MessageAs<NotifyPlayerStat>(aNotice))
    {
        const auto step = AcceptStatCall(aView, active, *stat, m_lastStat, m_stats.size());
        if (step != StatStep::Ignore)
        {
            m_lastStat = stat->ticket;
            if (step == StatStep::Queue)
                m_stats.push_back({*stat});
            else
                m_session.Send(MessageFrom<RequestStatResult>({stat->ticket, stat->body}));
        }
        return;
    }
    if (const auto* call = MessageAs<NotifyBodyCall>(aNotice))
    {
        const auto drop = m_input->Records().Receive(aView, *call, active);
        if (drop)
            m_input->Dropped(*drop);
        else
            m_calls.push_back(*call);
        return;
    }
    if (const auto* result = MessageAs<NotifyScriptPlaced>(aNotice))
    {
        const auto it = m_waits.find(result->ticket);
        if (it != m_waits.end() && MatchPlacement(it->second, *result))
            it->second.answer = *result;
        return;
    }
    if (const auto* menu = MessageAs<NotifyScriptMenu>(aNotice);
        menu && IsScriptMenu(menu->operation) && active)
    {
        m_open = *menu;
        m_waiting.reset();
    }
    if (const auto* check = MessageAs<NotifyCheckSight>(aNotice))
    {
        const SightKey key{check->viewer, check->target};
        if (AcceptWatch(aView, active, *check, Find(m_watches, key)))
            m_watches[key] = SightWatch{*check};
    }
}

void Scripts::RequestStage(GameLoop, const ScriptAction& aRequest, bool aInTransit)
{
    const auto entry = m_input->Records().AdmitStage(m_port != nullptr, aRequest, m_stages);
    if (entry == StageEntry::Full)
        m_input->Dropped(BodyDrop::StageLimit);
    else if (entry == StageEntry::Queue)
        m_stages.push_back({aRequest, aInTransit});
}

void Scripts::PresentStages()
{
    if (m_stages.empty() || !m_session.AcceptingInput())
        return;
    const auto view = m_input->View();
    for (const auto& [order, inTransit] : std::exchange(m_stages, {}))
    {
        switch (m_input->Records().DeliverStage(*view, order, inTransit))
        {
        case StageDelivery::Discard:
            continue;
        case StageDelivery::Wait:
            m_stages.push_back({order, inTransit});
            continue;
        case StageDelivery::Apply:
            break;
        }
        ScriptCause story{view->world, {{}, {}, order.player, order.character}};
        story.line.quest = order.stage.quest;
        story.story = true;
        m_port->Stage(story, order.stage);
    }
}

bool Scripts::Present(GameLoop, const CopyView& aView, uint64_t aNow)
{
    PresentStages();
    for (const auto& call : std::exchange(m_calls, {}))
    {
        if (!m_input->Records().Present(aView.local, call, m_session.AcceptingInput()))
            m_input->Dropped(BodyDrop::Owner);
        else if (!m_port || !m_port->Invoke(call.method))
            m_input->Dropped(BodyDrop::Rejected);
    }
    if (const auto warnings = m_input->TakeWarnings(); m_port && warnings)
        for (size_t i = 0; i < kBodyDropNames.size(); ++i)
            if (warnings & (1u << i))
                m_port->WarnScript(static_cast<BodyDrop>(i));
    const auto menu = std::exchange(m_open, {});
    if (!menu)
        return true;
    const auto plan = DeliverScriptMenu(aView, *menu, m_session.AcceptingInput(), m_port != nullptr, m_waiting, aNow);
    if (plan.step == MenuDelivery::Ignore)
        return true;
    m_waiting = plan.since;
    if (plan.step == MenuDelivery::Fail)
        return false;
    if (plan.step == MenuDelivery::Show && plan.target && m_port && m_port->Show(*menu, *plan.target))
        return true;
    m_open = menu;
    return true;
}

void Scripts::Shutdown(GameLoop aLoop, bool aReplaced)
{
    m_watches.clear();
    m_waits.clear();
    const auto plan = CloseScriptWorld(aReplaced);
    if (plan.release)
        for (const auto& entry : m_creations)
            ReleasePlacement(entry, nullptr);
    m_creations.clear();
    m_latest.clear();
    m_markers.clear();
    m_cleanup.clear();
    const auto waiting = m_input->ClosePlacements(plan.closed);
    m_stats.clear();
    Gifts(aLoop, nullptr);
    HostStats(0); // The closed inbox defaults live waits and forgets replaced stacks.
    if (plan.resume && m_port)
        for (const auto& [_, stack] : waiting)
            static_cast<void>(m_port->ReturnPlacement(stack, {}));
    const auto pending = m_input->sight.Close(aReplaced);
    if (m_port)
        for (const auto& result : pending)
            m_port->Resume(result.stack, result.sees);
}
} // namespace Coop
