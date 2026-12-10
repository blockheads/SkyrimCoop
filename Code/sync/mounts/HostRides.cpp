#include <mounts/HostRides.h>

#include <characters/HostCharacters.h>
#include <core/HostNetwork.h>
#include <core/HostPlayers.h>
#include <core/HostRouter.h>
#include <requests/HostLocks.h>

#include <Messages/CharacterMessages.h>
#include <Messages/MountMessages.h>
#include <Messages/SessionMessages.h>
#include <mounts/RidePart.h>

#include <algorithm>
#include <utility>

HostRides::HostRides(HostRouter& aRouter, HostNetwork& aNetwork, const HostPlayers& acPlayers, HostCharacters& aCharacters) noexcept
    : m_network(aNetwork)
    , m_players(acPlayers)
    , m_characters(aCharacters)
{
    aRouter.On(*this, &HostRides::OnMount);
    aRouter.On(*this, &HostRides::OnDismount);
    aRouter.On(*this, &HostRides::OnBoard);
    aRouter.On(*this, &HostRides::OnUnboard);
}

void HostRides::BindLocks(HostLocks& aLocks) noexcept
{
    m_pLocks = &aLocks;
    // A ride is Busy(kRide) on its rider and horse: on grant, the rider's game owns the horse; on clear, the host does.
    aLocks.Judge(Payloads::Lock::kRide, [this](const LockRequest& acRequest) -> uint8_t {
        const uint32_t cMountId = acRequest.Partner;
        const bool cSameOwner = m_characters.OwnerOf(cMountId) == m_characters.OwnerOf(acRequest.Starter);
        const bool cOk = m_characters.SeatsOf(cMountId) &&
                         !m_characters.PlayerRecordOf(cMountId, m_characters.OwnerOf(cMountId)) &&
                         (cSameOwner || m_characters.CanTake(cMountId));
        return cOk ? Payloads::Lock::kNone : Payloads::Lock::kCannotPair;
    });
    aLocks.OnSet(Payloads::Lock::kRide, [this](const LockRequest& acRequest, ConnectionId_t aTo) {
        const uint32_t cMountId = acRequest.Partner;
        m_characters.SetOwner(cMountId, aTo);
        if (RideSeats* pSeats = m_characters.SeatsOf(cMountId))
            pSeats->Rider = acRequest.Starter;
        NotifyMount notify;
        notify.RiderId = acRequest.Starter;
        notify.MountId = cMountId;
        spdlog::info("HostRides: {:x} rides {:x}, which is its game's now", aTo, cMountId);
        m_players.SendToOthers(notify, aTo); // its rider's game knows
    });
    aLocks.OnClear(Payloads::Lock::kRide, [this](uint32_t aStarter, uint32_t aMountId) {
        m_characters.SetOwner(aMountId, m_players.Host());
        if (const RideSeats* cpSeats = m_characters.SeatsOf(aMountId); cpSeats && cpSeats->Rider == aStarter)
            EndRide(aMountId, aStarter, false);
    });
}

// A rider's get-on began again (the engine refused a try, mounts.md): the other games seat its copy again.
void HostRides::OnMount(const MountRequest& acRequest, ConnectionId_t aSender) const noexcept
{
    const RideSeats* cpSeats = m_characters.SeatsOf(acRequest.MountId);
    if (m_characters.OwnerOf(acRequest.RiderId) == aSender && cpSeats && cpSeats->Rider == acRequest.RiderId)
        m_players.SendToOthers(MessageFrom<NotifyMount>(acRequest), aSender);
}

void HostRides::OnDismount(const DismountRequest& acRequest, ConnectionId_t aSender) noexcept
{
    if (m_characters.OwnerOf(acRequest.RiderId) != aSender || !m_characters.SeatsOf(acRequest.MountId) ||
        m_characters.PlayerRecordOf(acRequest.MountId, aSender) || m_characters.OwnerOf(acRequest.MountId) != aSender)
    {
        spdlog::warn("HostRides: {:x} took {:x} off {:x}, which it cannot", aSender, acRequest.RiderId, acRequest.MountId);
        return;
    }
    // Its hold's end follows this, and ends the ride: where a guest's game left the mount goes out with it.
    if (aSender != m_players.Host())
        m_left[acRequest.MountId] = acRequest.Whereabouts;
}

void HostRides::OnBoard(const BoardRequest& acRequest, ConnectionId_t aSender) noexcept
{
    RideSeats* pSeats = m_characters.SeatsOf(acRequest.MountId);
    if (m_characters.OwnerOf(acRequest.RiderId) != aSender || !pSeats ||
        m_characters.PlayerRecordOf(acRequest.MountId, m_characters.OwnerOf(acRequest.MountId)) || !pSeats->Rider ||
        pSeats->Rider == acRequest.RiderId)
    {
        spdlog::info("HostRides: {:x} cannot board {:x}: nobody else drives it", acRequest.RiderId, acRequest.MountId);
        NotifyMountRefused refused;
        static_cast<Payloads::Mount&>(refused) = acRequest;
        m_network.Send(aSender, refused, Net::kReliable);
        return;
    }
    auto& passengers = pSeats->Passengers;
    if (std::ranges::find(passengers, acRequest.RiderId) == passengers.end())
        passengers.push_back(acRequest.RiderId);
    spdlog::info("HostRides: {:x} rides along on {:x}, {:x} driving", acRequest.RiderId, acRequest.MountId, pSeats->Rider);
    // Its game seats it; its Ride part seats its copies (CharacterService).
    NotifyBoard notify;
    static_cast<Payloads::Mount&>(notify) = acRequest;
    m_network.Send(aSender, notify, Net::kReliable);
}

void HostRides::OnUnboard(const UnboardRequest& acRequest, ConnectionId_t aSender) noexcept
{
    RideSeats* pSeats = m_characters.SeatsOf(acRequest.MountId);
    if (m_characters.OwnerOf(acRequest.RiderId) != aSender || !pSeats)
        return;
    std::erase(pSeats->Passengers, acRequest.RiderId);
    SendUnboard(acRequest.RiderId, acRequest.MountId, aSender);
}

// Its ride ended with no exit clip (38705/40352, mounts.md): its copies need telling, as a lone rider's NotifyDismount.
void HostRides::SendUnboard(uint32_t aRiderId, uint32_t aMountId, ConnectionId_t aSender) noexcept
{
    NotifyUnboard notify;
    notify.RiderId = aRiderId;
    notify.MountId = aMountId;
    m_players.SendToOthers(notify, aSender, Net::kReliable);
}

void HostRides::EndRide(uint32_t aMountId, uint32_t aRiderId, bool aRelease) noexcept
{
    RideSeats* pSeats = m_characters.SeatsOf(aMountId);
    if (!pSeats)
        return;
    pSeats->Rider = 0;
    const auto cPassengers = std::exchange(pSeats->Passengers, {});
    NotifyDismount notify;
    notify.RiderId = aRiderId;
    notify.MountId = aMountId;
    if (const auto cLeft = m_left.extract(aMountId); !cLeft.empty())
        notify.Whereabouts = cLeft.mapped();
    m_players.SendToAll(notify);
    // Its passengers' games take them off at NotifyDismount; their copies, whose forced exit may never replay, as for
    // an unboard (a copy left linked reads the horse freed once it is deleted: mounts.md).
    for (const uint32_t cPassenger : cPassengers)
        SendUnboard(cPassenger, aMountId, m_characters.OwnerOf(cPassenger));
    if (aRelease && m_pLocks)
        m_pLocks->Release(aMountId, Payloads::Lock::kRide);
}

void HostRides::SendRides(ConnectionId_t aPlayer) const noexcept
{
    m_characters.ForEachCharacter([&](uint32_t aSessionId, ConnectionId_t, NotifyCharacterSpawn*, RideSeats& aSeats) {
        if (aSeats.Rider)
        {
            NotifyMount notify;
            notify.RiderId = aSeats.Rider;
            notify.MountId = aSessionId;
            m_network.Send(aPlayer, notify, Net::kReliable); // passengers: their Ride parts, on their spawns
        }
    });
}

bool HostRides::RideGranted(uint32_t aRider, const RecordPart& acPart) const noexcept
{
    RidePart ride;
    if (acPart.Kind != RecordKind::kRide || (Wire::FromBytes(acPart.Bytes, ride) && !ride.Mount))
        return true;
    const RideSeats* cpSeats = m_characters.SeatsOf(ride.Mount);
    return cpSeats && std::ranges::find(cpSeats->Passengers, aRider) != cpSeats->Passengers.end();
}

void HostRides::Removed(uint32_t aSessionId) noexcept
{
    // A rider gone: the mount is the host's again. A passenger gone: off the list.
    std::vector<uint32_t> ridden;
    m_characters.ForEachCharacter([&](uint32_t aMountId, ConnectionId_t, NotifyCharacterSpawn*, RideSeats& aSeats) {
        std::erase(aSeats.Passengers, aSessionId);
        if (aSeats.Rider == aSessionId)
            ridden.push_back(aMountId);
    });
    for (const uint32_t cMount : ridden)
        EndRide(cMount, aSessionId, true);
}

void HostRides::PlayerLeft(ConnectionId_t aPlayer, uint32_t aRider) noexcept
{
    std::vector<uint32_t> ridden;
    m_characters.ForEachCharacter([&](uint32_t aMountId, ConnectionId_t aOwner, NotifyCharacterSpawn*, RideSeats& aSeats) {
        if (aOwner == aPlayer && aSeats.Rider)
            ridden.push_back(aMountId);
    });
    // A mount it rides: the host's again, the rider gone.
    for (const uint32_t cMount : ridden)
        EndRide(cMount, aRider, true);
}
