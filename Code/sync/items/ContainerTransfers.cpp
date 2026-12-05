#include <ports/IPlayerBridge.h>
#include <core/FormIds.h>
#include <Messages/ContainerTransferRequest.h>
#include <items/ContainerTransfers.h>
#include <core/RunnerService.h>
#include <core/TransportService.h>
#include <core/SessionIds.h>
#include <core/CreatedIds.h>
#include <core/World.h>

namespace ContainerTransfers
{
bool Propose(World& aWorld, uint32_t aSource, uint32_t aTarget, Inventory::Entry aItem, bool aSteal) noexcept
{
    const uint32_t cPlayer = aWorld.ctx().at<IPlayerBridge&>().GetPlayerFormId();
    if (!aSource || !aTarget || aItem.Count <= 0 || (aSource != cPlayer && aTarget != cPlayer) ||
        !aWorld.GetTransport().IsOnline())
        return false;
    const bool cTake = aTarget == cPlayer;
    const uint32_t cContainer = cTake ? aSource : aTarget;
    aItem = Stack(std::move(aItem));
    aItem.Count *= cTake ? 1 : -1;
    aWorld.GetRunner().Queue([&aWorld, cContainer, cItem = std::move(aItem), aSteal] {
        ContainerTransferRequest request;
        if (!Name(aWorld, cContainer, request.ContainerActorId, request.Container))
            return;
        request.Item = cItem;
        request.Steal = aSteal;
        aWorld.GetTransport().Send(request);
    });
    return true;
}

bool Name(World& aWorld, uint32_t aContainer, uint32_t& arActor, GameId& arObject) noexcept
{
    if (const auto cActor = Utils::GetSessionIdByFormId(aContainer))
        arActor = *cActor;
    else if (const auto cObject = ToSession(aContainer))
        arObject = *cObject;
    else if (const auto cCreated = aWorld.ctx().at<CreatedIds>().ToSession(aContainer))
        arObject = *cCreated;
    else
        return false;
    return true;
}
} // namespace ContainerTransfers
