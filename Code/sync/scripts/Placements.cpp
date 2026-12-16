#include <Messages/StoryCallMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <scripts/Scripts.h>
#include <scripts/rules/Placement.h>
#include <utility>

namespace Coop
{
void Scripts::ResolvePlacement(PlayerId aSender, const ScriptPlace& aRequest)
{
    if (aRequest.action != PlacementAction::DisableMarker)
    {
        for (auto& pending : m_creations)
            if (const auto action = ResolveCreation(aSender, aRequest, pending))
            {
                pending.call.action = *action;
                break;
            }
        return;
    }

    // A consumed marker is the only reference the guest may hide after accepting it.
    const auto owner = m_markers.find(aSender);
    if (owner == m_markers.end())
        return;
    auto& issued = owner->second;
    const auto found = issued.find(aRequest.ticket);
    if (found == issued.end() || !IssuedMarker(aRequest, found->second))
        return;
    m_cleanup.push_back(found->second.object);
    issued.erase(found);
}

void Scripts::Leave(GameLoop, PlayerId aPlayer)
{
    std::erase_if(m_stages, [aPlayer](const PendingStage& aStage) { return aStage.order.player == aPlayer; });
    m_latest.erase(aPlayer);
    m_markers.erase(aPlayer);
    for (auto& row : m_creations)
        if (row.sender == aPlayer)
            row.call.action = PlacementAction::Abandon;
}

void Scripts::RequestPlacement(GameLoop, PlayerId aSender, const ScriptPlace& aRequest, uint64_t aNow)
{
    const auto* last = Find(m_latest, aSender);
    const auto step = ReceivePlacement(m_session.AcceptingInput(), m_session.Local(), aSender, aRequest,
                                       last ? *last : 0, m_creations);
    if (step == PlaceEntry::Ignore)
        return;
    if (step == PlaceEntry::Resolve)
        return ResolvePlacement(aSender, aRequest);
    m_latest[aSender] = aRequest.ticket;
    if (step == PlaceEntry::Refuse)
    {
        HostOutput(m_session).SendTo(aSender, MessageFrom<NotifyScriptPlaced>({aRequest.player, aRequest.ticket}));
        return;
    }
    m_creations.push_back({aSender, aRequest, aNow});
}

std::optional<ScriptPlaced> Scripts::TryPlacement(HostPlacement& aEntry, const CopyView& aView,
                                                  std::span<const ActorSource> aSources, const ScriptObjects& aObjects,
                                                  uint64_t aNow)
{
    const auto plan = DecideScriptPlacement(aEntry, *m_input->View(), aView, aSources, m_port != nullptr, aNow);
    switch (plan.step)
    {
    case PlaceStep::Wait: return {};
    case PlaceStep::Empty:
    case PlaceStep::Reply: return plan.reply;
    case PlaceStep::Create:
        if (!m_port || !plan.player)
            return {};
        aEntry.made = m_port->PlaceAtPlayer(*plan.player, aEntry.call.what);
        return CreatedPlacement(aEntry);
    case PlaceStep::Identify:
        if (!aEntry.made)
            return {};
        return PlacedObject(aEntry, aObjects.identify(aEntry.made->address));
    }
    return {};
}

void Scripts::ReleasePlacement(const HostPlacement& aEntry, const ScriptObjects* apObjects)
{
    if (!aEntry.made || !aEntry.made->address.handle || !m_port)
        return;
    m_port->DiscardPlacement(*aEntry.made);
    if (apObjects && !aEntry.made->actor)
        apObjects->discarded(aEntry.made->address);
}

void Scripts::FinishRequests(const CopyView& aView, std::span<const ActorSource> aSources,
                             const ScriptObjects& aObjects, uint64_t aNow)
{
    for (const auto id : std::exchange(m_cleanup, {}))
        aObjects.disable(id);
    for (auto it = m_creations.begin(); it != m_creations.end();)
    {
        const auto reply = TryPlacement(*it, aView, aSources, aObjects, aNow);
        const auto plan = CompletePlacement(*it, reply);
        if (plan.send && reply)
            HostOutput(m_session).SendTo(it->sender, MessageFrom<NotifyScriptPlaced>(*reply));
        if (plan.step == ScriptCreationStep::Offer)
        {
            it->offered = reply;
            it->started = aNow;
        }
        if (plan.step == ScriptCreationStep::Wait || plan.step == ScriptCreationStep::Offer)
        {
            ++it;
            continue;
        }
        if (plan.step == ScriptCreationStep::Marker && it->offered)
        {
            auto& issued = m_markers[it->sender];
            issued.emplace(it->call.ticket, *it->offered);
            if (TrimMarkers(issued.size()))
                issued.erase(issued.begin());
        }
        if (plan.step == ScriptCreationStep::Release)
            ReleasePlacement(*it, &aObjects);
        it = m_creations.erase(it);
    }
}

void Scripts::Placements(GameLoop, const CopyView& aView, std::span<const ActorSource> aSources,
                         const ScriptObjects& aObjects, uint64_t aNow)
{
    if (aView.here == aView.host)
    {
        FinishRequests(aView, aSources, aObjects, aNow);
        return;
    }
    for (const auto& request : m_input->DrainPlacements())
    {
        const auto post = PostPlacement(request, aView.local);
        if (post.wait)
            m_waits.emplace(request.ticket, GuestPlacement{request.player, aNow});
        if (post.send)
            m_session.Send(MessageFrom<RequestScriptPlace>(request));
    }
    for (auto it = m_waits.begin(); it != m_waits.end();)
    {
        const auto& wait = it->second;
        std::optional<LocalPlacement> result;
        const auto step = AwaitPlacement(wait, aView.local, aNow);
        if (step == LocalPlaceStep::Empty)
            result = LocalPlacement{};
        else if (wait.answer && (step == LocalPlaceStep::Read || step == LocalPlaceStep::Lookup))
        {
            const auto& answer = *wait.answer;
            const auto local = step == LocalPlaceStep::Lookup ? aObjects.here(answer.object) : std::nullopt;
            result = PlacedCopy(aView, answer, local);
        }
        if (!result)
        {
            ++it;
            continue;
        }
        const auto answer = wait.answer.value_or(ScriptPlaced{wait.player, it->first});
        const auto stack = m_input->FinishPlacement(answer, result->object);
        const bool returned = stack && m_port && m_port->ReturnPlacement(*stack, *result);
        const auto action = PlacementAcknowledgement(stack.has_value(), returned);
        m_session.Send(MessageFrom<RequestScriptPlace>({wait.player, it->first, {}, action}));
        it = m_waits.erase(it);
    }
}
} // namespace Coop
