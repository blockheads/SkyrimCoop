#include <actorstate/HostValues.h>

#include <characters/ActorPools.h>
#include <characters/HostCharacters.h>
#include <core/HostRouter.h>
#include <requests/HostLocks.h>
#include <Messages/ActorStateMessages.h>

namespace
{
void Keep(std::map<uint32_t, float>& aKept, const std::map<uint32_t, float>& acValues) noexcept
{
    for (const auto& [cKey, cValue] : acValues)
        aKept[cKey] = cValue;
}
} // namespace

HostValues::HostValues(HostRouter& aRouter, HostCharacters& aCharacters, const HostLocks& acLocks) noexcept
    : m_router(aRouter)
    , m_characters(aCharacters)
    , m_locks(acLocks)
{
    using enum HostRouter::Delivery;
    aRouter.Relay<ActorValueChangesRequest, NotifyActorValueChanges>(FromOwner, &ActorValueChangesRequest::Id);
    aRouter.Relay<ActorMaxValueChangesRequest, NotifyActorMaxValueChanges>(FromOwner, &ActorMaxValueChangesRequest::Id);
    aRouter.Relay<DeathStateChangeRequest, NotifyDeathStateChange>(FromOwner, &DeathStateChangeRequest::Id);
    aRouter.On(*this, &HostValues::OnActorKill);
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

void HostValues::OnActorKill(const ActorKillRequest& acRequest, ConnectionId_t aSender) const noexcept
{
    if (m_locks.PartnerOf(acRequest.Id, Payloads::Lock::kKillMove) != aSender)
    {
        spdlog::debug("HostValues: {:x} sent ActorKillRequest for {:x}, not its kill move starter", aSender, acRequest.Id);
        return;
    }
    m_router.Deliver(MessageFrom<NotifyActorKill>(acRequest), HostRouter::Delivery::ToOwner, acRequest.Id, aSender);
}
