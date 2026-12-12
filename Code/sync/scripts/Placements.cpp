#include <Messages/StoryCallMessages.h>
#include <algorithm>
#include <scripts/Scripts.h>
#include <scripts/rules/Placement.h>
#include <utility>

namespace Coop
{
void Scripts::Withdraw(PlayerId aSender, const ScriptPlace& aRequest)
{
    // Timeout may race the census. Do not create a withdrawn marker or leave one we already made visible.
    for (auto& pending : m_creations)
        if (pending.sender == aSender && pending.call.ticket == aRequest.ticket &&
            pending.call.player == aRequest.player)
        {
            pending.call.disable = true;
            return;
        }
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

void Scripts::RequestPlacement(GameLoop, PlayerId aSender, const ScriptPlace& aRequest, uint64_t aNow)
{
    if (!m_session.AcceptingInput() || !aRequest.ticket || aSender == m_session.Local())
        return;
    if (aRequest.disable)
    {
        Withdraw(aSender, aRequest);
        return;
    }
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
    const bool expired = PlacementExpired(aNow, aEntry.started);
    if (!aEntry.made)
    {
        if (!m_port || !owner || call.disable || expired)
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
    // A grant and its cancellation can cross between frames. Retire a marker even if its
    // birth report first became readable on the timeout frame.
    if (aEntry.made->actor)
    {
        if (expired || !owner || call.disable)
            return reply;
        const auto actor = PlacedActor(aEntry.made->address, aSources);
        if (!actor)
            return {};
        reply.actor = *actor;
        return reply;
    }
    const auto id = aObjects.identify(aEntry.made->address);
    const bool marker = TemporaryMarker(call.what, *aEntry.made);
    if (expired || !owner)
    {
        if (marker && id.birth != ActionId{})
            aObjects.disable(id);
        return reply;
    }
    if (id.birth == ActionId{})
        return {};
    reply.marker = marker;
    reply.object = id;
    return reply;
}

void Scripts::FinishRequests(const CopyView& aView, std::span<const ActorSource> aSources,
                             const ScriptObjects& aObjects, uint64_t aNow)
{
    for (const auto id : std::exchange(m_cleanup, {}))
        aObjects.disable(id);
    for (auto it = m_creations.begin(); it != m_creations.end();)
    {
        const auto reply = TryPlacement(*it, aView, aSources, aObjects, aNow);
        if (!reply)
        {
            ++it;
            continue;
        }
        if (reply->marker)
        {
            if (it->call.disable)
                aObjects.disable(reply->object);
            else
            {
                auto& issued = m_markers[it->sender];
                issued.emplace(reply->ticket, *reply);
                if (issued.size() > kMaxPlacements)
                    issued.erase(issued.begin());
            }
        }
        if (!it->call.disable)
            HostOutput(m_session).SendTo(it->sender, MessageFrom<NotifyScriptPlaced>(*reply));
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
        if (!request.disable)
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
        if ((!stack || !result->object.form) && (!wait.answer || answer.marker))
            m_session.Send(MessageFrom<RequestScriptPlace>({wait.player, it->first, {}, true}));
        it = m_waits.erase(it);
        if (stack && m_port)
            m_port->ReturnPlacement(*stack, *result);
    }
}
} // namespace Coop
