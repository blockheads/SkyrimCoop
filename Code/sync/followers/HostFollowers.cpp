#include <Messages/FollowerMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <followers/Followers.h>
#include <followers/rules/Orders.h>
#include <set>
#include <utility>

namespace Coop
{
void HostFollowers::WriteSnapshot(PlayerId aPlayer)
{
    for (const auto& [id, follower] : m_shown)
        m_out.SendTo(aPlayer, MessageFrom<NotifyFollower>(follower));
}

void HostFollowers::Send(std::map<SubjectId, PartyFollower> aNext)
{
    for (const auto& [id, before] : m_shown)
        if (!aNext.contains(id))
            m_out.Publish(MessageFrom<NotifyFollower>({before.body}));
    for (const auto& [id, follower] : aNext)
        if (const auto* before = Find(m_shown, id); !before || *before != follower)
            m_out.Publish(MessageFrom<NotifyFollower>(follower));
    m_shown = std::move(aNext);
}

void HostFollowers::Save(WorldSave& aRecords) const
{
    if (m_members.empty() && m_horses.empty())
        return;
    for (const auto& [form, member] : m_members)
        if (KeepPreference(aRecords.characters, member.prefers))
            aRecords.followers.push_back({form, member.ref.base, member.prefers});
    for (const auto& [character, horse] : m_horses)
        if (KeepPreference(aRecords.characters, character))
            aRecords.horses.push_back({horse.form, horse.base, character});
}

void HostFollowers::Restore(const WorldSave& aRecords)
{
    for (const auto& saved : aRecords.followers)
        if (KeepPreference(aRecords.characters, saved.character))
            m_members[saved.form] = {{saved.form, saved.base}, saved.character};
    for (const auto& horse : aRecords.horses)
        if (KeepPreference(aRecords.characters, horse.character))
            m_horses[horse.character] = {horse.form, horse.base};
}

void HostFollowers::Changed(FollowerEvent aEvent)
{
    if (m_port && ValidFollowerEvent(aEvent, m_world))
        m_events.push_back(aEvent);
}

void HostFollowers::Press(const FollowerRequest& aRequest, ActorFacts aPlayer, ActorFacts aTarget)
{
    if (m_port && AcceptPress(aRequest, m_numbers[aRequest.sender], aPlayer, aTarget, m_host))
    {
        m_numbers[aRequest.sender] = aRequest.press.number;
        m_presses.push_back(aRequest);
    }
}

void HostFollowers::Observe(const CompanionScene& aScene, std::span<const Leader> aParty)
{
    // A missing reference (unloaded cell) says nothing about membership. A different reference does.
    for (const auto& [form, actor] : aScene.actors)
    {
        const auto* old = Find(m_members, form);
        const auto next = ObserveFollower(actor, old);
        m_changed |= old && old->prefers != (next ? next->prefers : CharacterId{});
        if (next)
            m_members[form] = *next;
        else if (old)
            m_members.erase(form);
    }
    std::set<uint32_t> pressed;
    for (const auto& request : std::exchange(m_presses, {}))
        if (const auto action = ChooseActivation(request, aScene, aParty, pressed))
        {
            pressed.insert(action->form);
            m_port->Activate(action->target, action->player);
        }
}

void HostFollowers::Orders(const CompanionScene& aScene, std::span<const Leader> aParty)
{
    for (const auto& event : std::exchange(m_events, {}))
    {
        const auto* actor = Find(aScene.actors, event.form);
        auto* member = Find(m_members, event.form);
        if (!actor || actor->ref.handle != event.handle)
            continue;
        if (event.write == FollowerWrite::StartProcedure && StoryFollow(*actor, event.package))
        {
            auto& pursuit = m_story[event.form];
            if (pursuit.ref != actor->ref || pursuit.package != event.package)
                pursuit = {actor->ref, event.package};
            continue;
        }
        if (!member || member->ref.handle != event.handle)
            continue;
        if (event.write == FollowerWrite::StartProcedure)
        {
            member->package = event.package;
            continue;
        }
        if (event.write == FollowerWrite::Dismiss)
        {
            m_changed |= member->prefers != CharacterId{};
            member->prefers = {};
            continue;
        }
        const auto leader = FollowOrder(event, *actor, aParty);
        if (leader != CharacterId{} && leader != member->prefers)
        {
            member->prefers = leader;
            m_changed = true;
        }
    }
}

void HostFollowers::Follow(const CompanionScene& aScene, std::span<const Leader> aParty, uint64_t aNow)
{
    FollowTargets targets;
    std::vector<CompanionRef> restart;
    std::map<SubjectId, PartyFollower> visible;
    const auto apply = [&](uint32_t aForm, const FollowPlan& aPlan, FollowRetry& aRetry) {
        aRetry = aPlan.step.retry;
        if (aPlan.visible)
            visible[aPlan.visible->body.actor] = *aPlan.visible;
        if (aPlan.target)
        {
            targets[aForm] = *aPlan.target;
            if (aPlan.step.restart)
                restart.push_back(aPlan.target->follower);
        }
    };
    for (auto& [form, member] : m_members)
    {
        const auto plan = DecideFollower(Find(aScene.actors, form), member, aParty, m_host,
                                             Find(m_targets, form), aNow);
        apply(form, plan, member.retry);
    }
    for (auto it = m_story.begin(); it != m_story.end();)
    {
        auto& [form, pursuit] = *it;
        const auto plan = DecidePursuit(Find(aScene.actors, form), pursuit, aParty, Find(m_targets, form), aNow);
        if (!plan)
        {
            it = m_story.erase(it);
            continue;
        }
        pursuit.chosen = plan->chosen;
        apply(form, *plan, pursuit.retry);
        ++it;
    }
    // EvaluatePackage can synchronously resolve the new target.
    if (targets != m_targets)
    {
        m_targets = std::move(targets);
        m_port->Publish(m_targets);
    }
    for (const auto& actor : restart)
        m_port->Restart(actor);
    Send(std::move(visible));
}

bool HostFollowers::BetweenFrames(GameLoop, std::span<const ActorSource> aSources,
                                  std::span<const ActorSource> aTeammates, std::span<Leader> aParty, uint64_t aNow)
{
    if (!m_port)
        return false;
    const auto check = CheckFollowers(aNow, m_checkStory, m_members, m_story, m_party, aParty, m_teammates, aTeammates,
                                      !m_events.empty(), !m_presses.empty(), !m_rides.empty(), m_departure.has_value(),
                                      m_trip.landed.has_value());
    if (!check)
        return false;
    m_checkStory = *check;

    // Compare the serial roster before adding native handles and positions for this pick.
    m_party.assign(aParty.begin(), aParty.end());
    m_teammates.assign(aTeammates.begin(), aTeammates.end());
    for (auto& player : aParty)
        if (player.alive)
            m_port->Locate(player, player.player == m_host);
    std::vector<uint32_t> watch;
    watch.reserve(m_members.size() + m_events.size() + m_horses.size() + m_presses.size() +
                  m_trip.members.size() + m_rides.size() + aTeammates.size());
    for (const auto& source : aTeammates)
        watch.push_back(source.form);
    for (const auto& [form, member] : m_members)
        watch.push_back(form);
    for (const auto& [form, pursuit] : m_story)
        watch.push_back(form);
    for (const auto& event : m_events)
        watch.push_back(event.form);
    for (const auto& [player, horse] : m_horses)
        watch.push_back(horse.form);
    for (const auto& [form, member] : m_trip.members)
        watch.push_back(form);
    const auto include = [&](ActorLife aBody) {
        const auto source = std::ranges::find(aSources, aBody, &ActorSource::body);
        if (source != aSources.end() && source->handle)
            watch.push_back(source->form);
    };
    for (const auto& request : m_presses)
        include(request.press.target);
    for (const auto& [driver, horse] : m_rides)
        include(horse);
    std::ranges::sort(watch);
    watch.erase(std::unique(watch.begin(), watch.end()), watch.end());
    const auto scene = m_port->Read(aSources, watch);
    Observe(scene, aParty);
    Orders(scene, aParty);
    Horses(scene, aParty);
    Follow(scene, aParty, aNow);
    Travel(scene, aNow);
    return std::exchange(m_changed, false);
}

void HostFollowers::Shutdown(GameLoop, bool aReplaced)
{
    if (!m_port || m_targets.empty())
        return;
    m_port->Publish({});
    if (!aReplaced)
    {
        std::vector<uint32_t> forms;
        for (const auto& [form, target] : m_targets)
            forms.push_back(form);
        const auto scene = m_port->Read({}, forms);
        Leader local;
        m_port->Locate(local, true);
        for (const auto& [form, target] : m_targets)
            if (const auto* actor = Find(scene.actors, form);
                actor && actor->ref == target.follower && actor->teammate == !target.storyPackage &&
                RestartFollow(*actor, target.storyPackage ? target.storyPackage : m_members.at(form).package,
                              local.handle))
                m_port->Restart(target.follower);
    }
    m_targets.clear();
}
} // namespace Coop
