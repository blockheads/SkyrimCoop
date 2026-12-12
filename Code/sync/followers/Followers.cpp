#include <Messages/CopyMessages.h>
#include <Messages/FollowerMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <followers/Followers.h>
#include <followers/rules/Orders.h>
#include <set>
#include <utility>

namespace Coop
{
void Followers::Press(ActorLife aPlayer, ActorLife aTarget)
{
    if (m_session.AcceptingInput() && aPlayer != ActorLife{} && aTarget != ActorLife{})
        m_session.Send(MessageFrom<RequestFollowerPress>({aPlayer, aTarget, ++m_number}));
}

const PartyFollower* Followers::FindMember(ActorLife aBody) const
{
    const auto* current = Find(m_members, aBody.actor);
    return current && current->body == aBody ? current : nullptr;
}

void Followers::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* update = MessageAs<NotifyFollower>(aNotice))
    {
        if (update->member)
        {
            m_members[update->body.actor] = *update;
            if (m_port)
                m_port->Track(update->body, true);
        }
        else
            Remove(update->body);
    }
    if (const auto* gone = MessageAs<NotifyRetireActor>(aNotice))
        Remove(*gone);
}

void Followers::Remove(ActorLife aBody)
{
    if (!FindMember(aBody))
        return;
    m_members.erase(aBody.actor);
    if (m_port)
        m_port->Track(aBody, false);
}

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

namespace
{
std::set<CharacterId> SavedCharacters(const WorldSave& aRecords)
{
    std::set<CharacterId> ids;
    for (const auto& character : aRecords.characters)
        ids.insert(character.id);
    return ids;
}
} // namespace

void HostFollowers::Save(WorldSave& aRecords) const
{
    if (m_members.empty() && m_horses.empty())
        return;
    const auto ids = SavedCharacters(aRecords);
    for (const auto& [form, member] : m_members)
        if (ids.contains(member.prefers))
            aRecords.followers.push_back({form, member.ref.base, member.prefers});
    for (const auto& [character, horse] : m_horses)
        if (ids.contains(character))
            aRecords.horses.push_back({horse.form, horse.base, character});
}

void HostFollowers::Restore(const WorldSave& aRecords)
{
    const auto ids = SavedCharacters(aRecords);
    for (const auto& saved : aRecords.followers)
        if (ids.contains(saved.character))
            m_members[saved.form] = {{saved.form, saved.base}, saved.character};
    for (const auto& horse : aRecords.horses)
        if (ids.contains(horse.character))
            m_horses[horse.character] = {horse.form, horse.base};
}

void HostFollowers::Changed(FollowerEvent aEvent)
{
    if (m_port && (aEvent.world == WorldId{} || aEvent.world == m_world) && aEvent.form && aEvent.form != 0x14 &&
        aEvent.handle)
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

void HostFollowers::Observe(const CompanionScene& aScene, std::span<const Leader> aParty, uint64_t aNow)
{
    // A missing reference (unloaded cell) says nothing about membership. A different reference does.
    for (const auto& [form, actor] : aScene.actors)
    {
        if (const auto* old = Find(m_members, form);
            old && (!IsFollower(actor) || old->ref.base != actor.ref.base ||
                    (old->ref.handle && old->ref.handle != actor.ref.handle)))
        {
            m_changed |= old->prefers != CharacterId{};
            m_members.erase(form);
        }
        if (IsFollower(actor))
            m_members[form].ref = actor.ref;
    }
    std::erase_if(m_activations, [&](const auto& aRow) { return aNow >= aRow.second.second; });
    for (const auto& request : std::exchange(m_presses, {}))
    {
        const auto player = std::ranges::find(aParty, request.sender, &Leader::player);
        if (player == aParty.end() || player->body != request.press.player || !player->alive || !player->handle)
            continue;
        for (const auto& [form, actor] : aScene.actors)
        {
            if (actor.body != request.press.target || actor.disabled || actor.commanded ||
                !RequestActivation(actor.ref.base, actor.dead, actor.teammate) || m_activations.contains(form))
                continue;
            const LineCause cause{{}, actor.body, player->player, player->body};
            m_activations[form] = {cause, aNow + 5000};
            m_port->Activate(actor.ref, player->handle);
            break;
        }
    }
}

void HostFollowers::Orders(const CompanionScene& aScene, std::span<const Leader> aParty)
{
    for (auto event : std::exchange(m_events, {}))
    {
        const auto* actor = Find(aScene.actors, event.form);
        auto* member = Find(m_members, event.form);
        if (!actor || !member || member->ref.handle != event.handle)
            continue;
        if (event.write == FollowerWrite::StartProcedure)
        {
            member->package = event.package;
            continue;
        }
        if (event.write == FollowerWrite::Recruit)
        {
            if (const auto press = m_activations.extract(event.form);
                press && press.mapped().first.speaker == actor->body && event.cause.player == PlayerId{})
                event.cause = press.mapped().first;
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
    for (auto& [form, member] : m_members)
    {
        const auto* actor = Find(aScene.actors, form);
        if (!actor)
            continue;
        const auto* leader = actor->waiting ? nullptr : FollowWhom(aParty, member.prefers, m_host, actor->place);
        if (actor->body != ActorLife{})
            visible[actor->body.actor] = {actor->body, leader ? leader->body : ActorLife{}, true, actor->waiting};
        if (!leader)
        {
            member.retry = {};
            continue;
        }
        targets[form] = {actor->ref, leader->handle, leader->sneaking};
        const auto* previous = Find(m_targets, form);
        const bool changed = !previous || previous->leader != leader->handle || previous->follower != actor->ref;
        const auto step = NextFollow(*actor, member.package, leader->handle, changed, member.retry, aNow);
        member.retry = step.retry;
        if (step.restart)
            restart.push_back(actor->ref);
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

bool HostFollowers::BetweenFrames(GameLoop, std::span<const ActorSource> aSources, std::span<Leader> aParty,
                                  uint64_t aNow)
{
    if (!m_port || (aNow < m_nextRead && m_events.empty() && m_presses.empty() && m_rides.empty() && !m_departure &&
                    !m_trip.landed))
        return false;
    m_nextRead = aNow + 200;
    for (auto& player : aParty)
        if (player.alive)
            m_port->Locate(player, player.player == m_host);
    std::vector<uint32_t> watch;
    for (const auto& [form, member] : m_members)
        watch.push_back(form);
    for (const auto& event : m_events)
        watch.push_back(event.form);
    for (const auto& [player, horse] : m_horses)
        watch.push_back(horse.form);
    for (const auto& request : m_presses)
        for (const auto& source : aSources)
            if (source.body == request.press.target)
                watch.push_back(source.form);
    const auto scene = m_port->Read(aSources, watch);
    Observe(scene, aParty, aNow);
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
                actor && actor->ref == target.follower && RestartFollow(*actor, m_members.at(form).package, local.handle))
                m_port->Restart(target.follower);
    }
    m_targets.clear();
}
} // namespace Coop
