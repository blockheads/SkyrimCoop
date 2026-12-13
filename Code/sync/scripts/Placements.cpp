#include <Messages/StoryCallMessages.h>
#include <algorithm>
#include <scripts/Scripts.h>
#include <scripts/rules/Placement.h>
#include <utility>

namespace Coop
{
void Scripts::ResolvePlacement(PlayerId aSender, const ScriptPlace& aRequest)
{
    if (aRequest.action != PlacementAction::DisableMarker)
    {
        const auto pending = std::ranges::find_if(m_creations, [&](const HostPlacement& aRow) {
            return aRow.sender == aSender && aRow.call.ticket == aRequest.ticket && aRow.call.player == aRequest.player;
        });
        if (pending == m_creations.end() || pending->call.action != PlacementAction::Create)
            return;
        // Resolve on the next placement pass, after the party and the current time are published.
        if (aRequest.action == PlacementAction::Abandon || (aRequest.action == PlacementAction::Keep && pending->offered))
            pending->call.action = aRequest.action;
        return;
    }

    // A consumed marker is the only reference the guest may hide after accepting it.
    const auto owner = m_markers.find(aSender);
    if (owner == m_markers.end())
        return;
    auto& issued = owner->second;
    const auto found = issued.find(aRequest.ticket);
    if (found == issued.end() || found->second.player != aRequest.player)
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
    if (!m_session.AcceptingInput() || !aRequest.ticket || aSender == m_session.Local())
        return;
    if (aRequest.action != PlacementAction::Create)
        return ResolvePlacement(aSender, aRequest);
    // The guest assigns tickets in posting order and sends them on the reliable stream.
    auto& last = m_latest[aSender];
    if (aRequest.ticket <= last)
        return;
    last = aRequest.ticket;
    if (std::cmp_greater_equal(std::ranges::count(m_creations, aSender, &HostPlacement::sender), kMaxPlacements))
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
    const auto& call = aEntry.call;
    ScriptPlaced reply{call.player, call.ticket};
    const auto view = m_input->View();
    const auto* owner = PlacementOwner(*view, aEntry.sender, call);
    if (call.action == PlacementAction::Abandon || !owner || PlacementExpired(aNow, aEntry.started))
        return reply;
    if (aEntry.offered)
        return {};
    if (!aEntry.made)
    {
        if (!m_port)
            return reply;
        const auto player = aView.actors.find(owner->body.actor);
        if (!owner->copy || player == aView.actors.end() || !player->second.ready)
            return {};
        aEntry.made = m_port->PlaceAtPlayer(*owner->copy, call.what);
        // Creation is never retried. The census and 13723 observation can arrive in later frames.
        if (!aEntry.made->address.handle || aEntry.made->address.form < 0xff000000)
            return reply;
        return {};
    }
    if (aEntry.made->actor)
    {
        const auto actor = PlacedActor(aEntry.made->address, aSources);
        if (!actor)
            return {};
        reply.actor = *actor;
        return reply;
    }
    const auto id = aObjects.identify(aEntry.made->address);
    if (id.birth == ActionId{})
        return {};
    reply.marker = TemporaryMarker(call.what, *aEntry.made);
    reply.object = id;
    return reply;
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
        if (!reply && it->call.action == PlacementAction::Keep)
        {
            // TryPlacement has checked the owner's current life and the deadline even for a late Keep.
            if (const auto& offer = it->offered; offer && offer->marker)
            {
                auto& issued = m_markers[it->sender];
                issued.emplace(it->call.ticket, *offer);
                if (issued.size() > kMaxPlacements)
                    issued.erase(issued.begin());
            }
            it = m_creations.erase(it);
            continue;
        }
        if (!reply)
        {
            ++it;
            continue;
        }
        if (it->call.action == PlacementAction::Create && !it->offered)
            HostOutput(m_session).SendTo(it->sender, MessageFrom<NotifyScriptPlaced>(*reply));
        if (reply->actor != ActorLife{} || reply->object.birth != ActionId{})
        {
            // Sending the address alone does not prove that Skyrim received a usable local reference.
            it->offered = *reply;
            it->started = aNow;
            ++it;
            continue;
        }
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
        if (request.action == PlacementAction::Create)
            m_waits.emplace(request.ticket, GuestPlacement{request.player, aNow});
        if (request.player == aView.local)
            m_session.Send(MessageFrom<RequestScriptPlace>(request));
    }
    for (auto it = m_waits.begin(); it != m_waits.end();)
    {
        const auto& wait = it->second;
        std::optional<LocalPlacement> result;
        if (wait.player != aView.local || PlacementExpired(aNow, wait.started))
            result = LocalPlacement{};
        else if (wait.answer)
        {
            const auto& answer = *wait.answer;
            const auto local = answer.object.birth != ActionId{} ? aObjects.here(answer.object) : std::nullopt;
            result = PlacedCopy(aView, answer, local);
        }
        if (!result)
        {
            ++it;
            continue;
        }
        const auto answer = wait.answer.value_or(ScriptPlaced{wait.player, it->first});
        const auto stack = m_input->FinishPlacement(answer, result->object);
        const bool kept = stack && m_port && m_port->ReturnPlacement(*stack, *result);
        const auto action = kept ? PlacementAction::Keep : PlacementAction::Abandon;
        m_session.Send(MessageFrom<RequestScriptPlace>({wait.player, it->first, {}, action}));
        it = m_waits.erase(it);
    }
}
} // namespace Coop
