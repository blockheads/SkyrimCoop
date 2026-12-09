#include <copy/HandOver/HandOverService.h>

#include <characters/CharacterService.h>
#include <core/FormIdComponent.h>
#include <core/LocalComponent.h>
#include <core/TransportService.h>
#include <core/World.h>
#include <Messages/CharacterMessages.h>
#include <movement/InterpolationComponent.h>

HandOverService::HandOverService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    Listen<NotifyHold, &HandOverService::OnHold>(m_connections, aDispatcher, this);
    Listen<NotifyHoldEnd, &HandOverService::OnHoldEnd>(m_connections, aDispatcher, this);
}

void HandOverService::OnHold(const NotifyHold& acMessage) noexcept
{
    if (acMessage.Reason != Payloads::Hold::kNone)
        return; // refused: nothing changes games
    const entt::entity cFor = m_world.GetActorIndex().BySession<FormIdComponent>(acMessage.ForId);
    const bool cMine = cFor != entt::null && m_world.all_of<LocalComponent>(cFor);
    bool taken = true;
    for (const auto& cMember : acMessage.Members)
        if (cMember.Take)
            taken &= Follow(cMember.ActorId, cMine, true);
    if (taken)
        return;
    spdlog::warn("Hold {} for {:X}: this game cannot take its members, ended", acMessage.HoldId, acMessage.ForId);
    HoldEndRequest request;
    request.HoldId = acMessage.HoldId;
    m_transport.Send(request);
}

void HandOverService::OnHoldEnd(const NotifyHoldEnd& acMessage) noexcept
{
    for (const auto& cMember : acMessage.Members)
        if (cMember.Take && !Follow(cMember.ActorId, m_world.IsHosting(), false))
            spdlog::error("Actor {:X}: its hold ended, but the host's game cannot take it back", cMember.ActorId);
}

bool HandOverService::Follow(uint32_t aSessionId, bool aMine, bool aForHold) noexcept
{
    const entt::entity cEntity = m_world.GetActorIndex().BySession<FormIdComponent>(aSessionId);
    if (cEntity == entt::null)
        return !aMine || !aForHold; // not here: nothing to take back, but none to hold
    const uint32_t cFormId = m_world.get<FormIdComponent>(cEntity).Id;
    const bool cWasMine = m_world.all_of<LocalComponent>(cEntity);
    if (aMine)
        // A blow its copy's clip struck before the grant counted under the copy's kill hold: it runs here now (40036).
        return cWasMine || m_world.GetCharacterService().TakeOwnership(cFormId, aSessionId, cEntity, aForHold);
    if (cWasMine)
        m_world.GetCharacterService().GiveUpOwnership(cEntity, aSessionId, cFormId);
    else if (auto* pInterpolation = m_world.try_get<InterpolationComponent>(cEntity))
        pInterpolation->RestartTick = 0; // another owner's clock from here
    return true;
}
