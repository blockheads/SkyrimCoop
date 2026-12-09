#include <actorstate/HostValues.h>

#include <characters/ActorPools.h>
#include <characters/HostCharacters.h>
#include <core/HostRouter.h>
#include <Messages/ActorStateMessages.h>

namespace
{
void Keep(std::map<uint32_t, float>& aKept, const std::map<uint32_t, float>& acValues) noexcept
{
    for (const auto& [cKey, cValue] : acValues)
        aKept[cKey] = cValue;
}
} // namespace

HostValues::HostValues(HostRouter& aRouter, HostCharacters& aCharacters) noexcept
    : m_characters(aCharacters)
{
    using enum HostRouter::Delivery;
    aRouter.Relay<ActorValueChangesRequest, NotifyActorValueChanges>(FromOwner, &ActorValueChangesRequest::Id);
    aRouter.Relay<ActorMaxValueChangesRequest, NotifyActorMaxValueChanges>(FromOwner, &ActorMaxValueChangesRequest::Id);
    aRouter.Relay<DeathStateChangeRequest, NotifyDeathStateChange>(FromOwner, &DeathStateChangeRequest::Id);
    aRouter.Relay<ActorKillRequest, NotifyActorKill>(FromHolder, &ActorKillRequest::Id);
    aRouter.Relay<HealthChangeBroadcastRequest, NotifyHealthChangeBroadcast>(ToOwner, &HealthChangeBroadcastRequest::Id);
    aRouter.Watch(*this, &HostValues::OnValues);
    aRouter.Watch(*this, &HostValues::OnMaxValues);
}

void HostValues::OnValues(const ActorValueChangesRequest& acRequest, ConnectionId_t aSender) noexcept
{
    auto* pRecord = m_characters.PlayerRecordOf(acRequest.Id, aSender);
    if (!pRecord)
        return;
    Keep(pRecord->InitialActorValues.ActorValuesList, acRequest.Values);
    auto& temporary = pRecord->InitialActorValues.ActorTemporaryValuesList;
    for (const auto& [cIndex, cValue] : acRequest.TemporaryValues)
        if (ActorPools::IsPool(cIndex))
            temporary[cIndex] = cValue;
}

void HostValues::OnMaxValues(const ActorMaxValueChangesRequest& acRequest, ConnectionId_t aSender) noexcept
{
    if (auto* pRecord = m_characters.PlayerRecordOf(acRequest.Id, aSender))
        Keep(pRecord->InitialActorValues.ActorMaxValuesList, acRequest.Values);
}
