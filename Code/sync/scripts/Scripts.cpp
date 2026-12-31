#include <Messages/CharacterSheetMessages.h>
#include <Messages/StoryCallMessages.h>
#include <algorithm>
#include <scripts/Scripts.h>
#include <scripts/rules/Body.h>
#include <scripts/rules/Orders.h>
#include <scripts/rules/Sight.h>
#include <utility>

namespace Coop
{
namespace
{
std::optional<ActorKey> Binding(const CopyView& aView, const ScriptProfile& aProfile)
{
    const auto it = aView.actors.find(aProfile.body.actor);
    if (it == aView.actors.end() || !it->second.binding || it->second.binding->body != aProfile.body ||
        !it->second.record.player || it->second.record.owner != aProfile.player)
        return {};
    return it->second.binding;
}

bool SameTargets(const ScriptView& aPrevious, std::span<const ActorSource> aSources)
{
    size_t actors{};
    for (const auto& source : aSources)
        if (source.form && source.handle)
        {
            const auto it = aPrevious.targets.find(source.form);
            if (it == aPrevious.targets.end() || it->second != source.body)
                return false;
            ++actors;
        }
    return actors == aPrevious.targets.size();
}

std::shared_ptr<const ScriptBalances> CountBags(std::span<const ScriptProfile> aProfiles, uint64_t aVersion,
                                                int64_t aGold)
{
    auto amounts = std::make_shared<ScriptBalances>();
    amounts->version = aVersion;
    amounts->gold = aGold;
    for (const auto& player : aProfiles)
    {
        auto& bag = amounts->bags[player.player];
        for (const auto& [key, count] : player.bag)
            if (count > 0)
            {
                bag[key.base] += count;
                if (!key.RequiresActorState())
                    amounts->spendable[key.base] += count;
            }
    }
    return amounts;
}
} // namespace

Scripts::Scripts(Session& aSession, PlayerId aHost, ActorLife aLocal, ScriptPort* apPort)
    : m_session(aSession), m_port(apPort),
      m_input(std::make_shared<ScriptCallbacks>(
          ScriptView{aSession.World(), aSession.Local(), aHost, {{aSession.Local(), aLocal}}},
          apPort ? apPort->PersonalQuests(BodyRecord) : std::vector<uint32_t>{}))
{
}

// The host engine already relays its own player's events. Compare net guest changes only after entry.
void Scripts::HearChanges(const CopyView& aView, std::span<const ScriptProfile> aProfiles, const ScriptView& aBefore,
                          const ScriptBalances& aAfter)
{
    for (const auto& profile : aProfiles)
    {
        const auto* previous = aBefore.Member(profile.player);
        if (profile.player == aView.here || !previous || previous->body != profile.body)
            continue;
        const auto& before = aBefore.balances->bags.at(profile.player);
        const auto& after = aAfter.bags.at(profile.player);
        const ScriptCause cause{aView.world, {{}, {}, profile.player, profile.body}};
        const auto hear = [&](ItemId aItem, int64_t aAmount) {
            if (aAmount && aAmount <= INT32_MAX && aAmount >= -INT32_MAX)
                m_port->Hear(cause, aItem, static_cast<int32_t>(aAmount));
        };
        for (const auto& [item, count] : after)
            hear(item, count - (before.contains(item) ? before.at(item) : 0));
        for (const auto& [item, count] : before)
            if (!after.contains(item))
                hear(item, -count);
    }
}

void Scripts::Publish(GameLoop, const CopyView& aView, std::span<const ActorSource> aSources,
                      std::span<const ScriptProfile> aProfiles, uint64_t aVersion, int64_t aGold)
{
    const auto old = m_input->View();
    if (aView.here != aView.host)
    {
        if (old->party.front().body != aView.local)
            m_input->Publish({aView.world, aView.here, aView.host, {{aView.here, aView.local}}});
        return;
    }

    // The native copy owns its skills and perks. Only rebuild the routing view for a changed
    // roster, bag, personal counter or live target.
    const auto same = [&](const ScriptProfile& profile, const ScriptMember& member) {
        return profile.player == member.player && profile.body == member.body && profile.alive == member.alive &&
               profile.travelling == member.travelling &&
               profile.counters == member.counters && Binding(aView, profile) == member.copy &&
               (!member.copy || !m_port || member.handle);
    };
    if (old->balances && old->balances->version == aVersion && std::ranges::equal(aProfiles, old->party, same) &&
        SameTargets(*old, aSources))
        return;

    ScriptView next{aView.world, aView.here, aView.host};
    next.balances = old->balances;
    if (!next.balances || next.balances->version != aVersion)
        next.balances = CountBags(aProfiles, aVersion, aGold);
    next.party.reserve(aProfiles.size());
    for (const auto& profile : aProfiles)
    {
        ScriptMember member{profile.player, profile.body, Binding(aView, profile)};
        member.alive = profile.alive;
        member.travelling = profile.travelling;
        member.counters = profile.counters;
        if (member.copy)
        {
            if (const auto* previous = old->Member(member.player); previous && previous->copy == member.copy)
                member.handle = previous->handle;
            if (!member.handle && m_port)
                member.handle = m_port->Handle(*member.copy);
        }
        next.party.push_back(std::move(member));
    }
    // Source zero is the local character. NPCs are resolved by their live form on this game only.
    for (const auto& source : aSources)
        if (source.form && source.handle)
            next.targets.emplace(source.form, source.body);
    const auto balances = next.balances;
    m_input->Publish(std::move(next));
    if (m_port && old->balances && balances != old->balances)
        HearChanges(aView, aProfiles, *old, *balances);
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
        const auto player = std::ranges::find(view->party, call.body, &ScriptMember::body);
        if (m_session.AcceptingInput() && view->host == view->local && player != view->party.end() &&
            player->player != view->local && !player->travelling)
            HostOutput(m_session).SendTo(player->player, MessageFrom<NotifyBodyCall>(call));
        else
            m_input->Dropped(player != view->party.end() && player->travelling ? BodyDrop::Travelling : BodyDrop::Owner);
    }
    for (const auto& order : m_input->Drain())
        if (m_session.AcceptingInput())
            m_session.Send(MessageFrom<RequestScriptAction>(order));
}

void Scripts::OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aView)
{
    // A life assignment earlier in this batch is already in Copies. The VM view updates between frames.
    const bool guest = aView.here != aView.host && m_session.AcceptingInput();
    if (const auto* stat = MessageAs<NotifyPlayerStat>(aNotice))
    {
        if (guest && stat->ticket > m_lastStat && stat->body == aView.local && ValidStat(*stat))
        {
            m_lastStat = stat->ticket;
            if (m_stats.size() < kMaxStatCalls)
                m_stats.push_back({*stat});
            else
                m_session.Send(MessageFrom<RequestStatResult>({stat->ticket, stat->body}));
        }
        return;
    }
    if (const auto* call = MessageAs<NotifyBodyCall>(aNotice))
    {
        if (!guest || call->body != aView.local || !m_input->BodyQuest(call->method.quest))
            m_input->Dropped(BodyDrop::Owner);
        else if (!ValidMethod(call->method))
            m_input->Dropped(BodyDrop::Argument);
        else
            m_calls.push_back(*call);
        return;
    }
    if (const auto* result = MessageAs<NotifyScriptPlaced>(aNotice))
    {
        const auto it = m_waits.find(result->ticket);
        if (it != m_waits.end() && it->second.player == result->player && !it->second.answer)
            it->second.answer = *result;
        return;
    }
    if (const auto* menu = MessageAs<NotifyScriptMenu>(aNotice);
        menu && IsScriptMenu(menu->operation) && m_session.AcceptingInput())
    {
        m_open = *menu;
        m_waiting.reset();
    }
    if (const auto* check = MessageAs<NotifyCheckSight>(aNotice); check && guest && CanCheckSight(*check, aView.local))
    {
        auto& watch = m_watches[{check->viewer, check->target}];
        if (check->ticket >= watch.check.ticket)
            watch = SightWatch{*check};
    }
}

void Scripts::RequestStage(GameLoop, const ScriptAction& aRequest, bool aInTransit)
{
    if (!m_port || !m_input->BodyQuest(aRequest.stage.source) ||
        std::ranges::find(m_stages, aRequest, &PendingStage::order) != m_stages.end())
        return;
    if (m_stages.size() >= 16)
        m_input->Dropped(BodyDrop::StageLimit);
    else
        m_stages.push_back({aRequest, aInTransit});
}

void Scripts::PresentStages()
{
    if (m_stages.empty() || !m_session.AcceptingInput())
        return;
    const auto view = m_input->View();
    for (const auto& [order, inTransit] : std::exchange(m_stages, {}))
    {
        if (!m_input->BodyQuest(order.stage.source) || m_input->BodyQuest(order.stage.quest))
            continue;
        switch (DecideStageDelivery(*view, order, inTransit))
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
        if (!m_session.AcceptingInput() || call.body != aView.local || !m_input->BodyQuest(call.method.quest))
            m_input->Dropped(BodyDrop::Owner);
        else if (!m_port || !m_port->Invoke(call.method))
            m_input->Dropped(BodyDrop::Rejected);
    }
    if (const auto warnings = m_input->TakeWarnings(); m_port && warnings)
        for (size_t i = 0; i < kBodyDropNames.size(); ++i)
            if (warnings & (1u << i))
                m_port->WarnScript(static_cast<BodyDrop>(i));
    const auto menu = std::exchange(m_open, {});
    if (!menu || !m_port || !m_session.AcceptingInput() || menu->character != aView.local)
        return true;
    if (!m_waiting)
        m_waiting = aNow;
    constexpr uint64_t waitMs = 2000;
    if (aNow - *m_waiting >= waitMs)
        return false;
    const auto it = aView.actors.find(menu->target.actor);
    if (it != aView.actors.end())
    {
        const auto& row = it->second;
        if (row.record.player || row.record.actor.state.dead || row.record.actor.body != menu->target)
            return false;
        if (row.ready && row.binding && row.binding->body == menu->target && m_port->Show(*menu, *row.binding))
            return true;
    }
    m_open = menu;
    return true;
}

void Scripts::Shutdown(GameLoop aLoop, bool aReplaced)
{
    m_watches.clear();
    m_waits.clear();
    if (!aReplaced)
        for (const auto& entry : m_creations)
            ReleasePlacement(entry, nullptr);
    m_creations.clear();
    m_latest.clear();
    m_markers.clear();
    m_cleanup.clear();
    const auto waiting = m_input->ClosePlacements(aReplaced);
    m_stats.clear();
    Gifts(aLoop, nullptr);
    HostStats(0); // The closed inbox defaults live waits and forgets replaced stacks.
    if (!aReplaced && m_port)
        for (const auto& [_, stack] : waiting)
            static_cast<void>(m_port->ReturnPlacement(stack, {}));
    const auto pending = m_input->sight.Close(aReplaced);
    if (m_port)
        for (const auto& result : pending)
            m_port->Resume(result.stack, result.sees);
}
} // namespace Coop
