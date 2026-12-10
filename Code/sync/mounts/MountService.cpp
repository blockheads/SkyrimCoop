// Riding, boarding and getting off.
#include <animation/GraphStreamService.h>
#include <mounts/MountService.h>
#include <characters/CharacterService.h>
#include <core/TransportService.h>
#include <movement/InterpolationComponent.h>
#include <properties/LockService.h>

#include <core/FormIdComponent.h>
#include <core/LocalComponent.h>
#include <core/RemoteComponent.h>
#include <core/PlayerComponent.h>

#include <mounts/MountEvent.h>
#include <mounts/DismountEvent.h>
#include <mounts/BoardEvent.h>

#include <core/CopyRecords.h>
#include <mounts/RidePart.h>
#include <animation/ActorStateRules.h>

#include <ports/IActorBridge.h>
#include <ports/IFormBridge.h>
#include <ports/IPlayerBridge.h>


#include <core/World.h>
#include <core/SessionIds.h>
#include <core/FormIds.h>

#include <Messages/CharacterMessages.h>
#include <Messages/MountMessages.h>
#include <animation/GraphStream.h>
#include <characters/CharacterInternal.h>

MountService::MountService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, IActorBridge& aActorBridge,
                           IPlayerBridge& aPlayerBridge, CharacterService& aCharacters) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
    , m_actorBridge(aActorBridge)
    , m_playerBridge(aPlayerBridge)
    , m_characters(aCharacters)
{
    m_world.ctx().at<CopyRecords>().Register(
        RecordKind::kRide, [this](uint32_t aId, const std::string& acBytes) { return ApplyRide(aId, acBytes); },
        [this](uint32_t aFormId) -> std::optional<std::string> {
            if (aFormId != m_playerBridge.GetPlayerFormId() || !m_boardedMount)
                return std::nullopt;
            return Wire::ToBytes(RidePart{m_world.GetFrameTick(), m_boardedMount});
        });
    Listen<MountEvent, &MountService::OnMountEvent>(m_connections, aDispatcher, this);
    Listen<NotifyMount, &MountService::OnNotifyMount>(m_connections, aDispatcher, this);
    Listen<NotifyMountRefused, &MountService::OnNotifyMountRefused>(m_connections, aDispatcher, this);
    Listen<BoardEvent, &MountService::OnBoardEvent>(m_connections, aDispatcher, this);
    Listen<NotifyBoard, &MountService::OnNotifyBoard>(m_connections, aDispatcher, this);
    Listen<DismountEvent, &MountService::OnDismountEvent>(m_connections, aDispatcher, this);
    Listen<NotifyDismount, &MountService::OnNotifyDismount>(m_connections, aDispatcher, this);
    Listen<NotifyUnboard, &MountService::OnNotifyUnboard>(m_connections, aDispatcher, this);
    Listen<LockChangedEvent, &MountService::OnLock>(m_connections, aDispatcher, this);
    Listen<NotifyLockRefused, &MountService::OnLockRefused>(m_connections, aDispatcher, this);
}

uint32_t MountService::RiddenMount() const noexcept
{
    const auto cRide = m_rides.find(m_characters.CharacterId());
    return cRide != m_rides.end() ? cRide->second : 0;
}

bool MountService::IsPartyMount(uint32_t aSessionId) const noexcept
{
    return m_partyMounts.contains(aSessionId);
}

void MountService::ApplyDueRides() noexcept
{
    // Each due part waits again in ApplyRide; one whose record went is dropped.
    for (const uint32_t cId : std::exchange(m_dueRides, {}))
        m_world.ctx().at<CopyRecords>().ApplyAgain(cId, RecordKind::kRide);
    EndRefusedRide();
    // A driver held off our player's mount: linked once our player is off it.
    for (auto it = m_heldRides.begin(); it != m_heldRides.end();)
    {
        if (HoldsRideOn(it->first, m_characters.FormOfSession(it->first)))
        {
            ++it;
            continue;
        }
        NotifyMount again;
        again.MountId = it->first;
        again.RiderId = it->second;
        it = m_heldRides.erase(it);
        OnNotifyMount(again);
    }
}

// Our player's refused ride ends once its get-on is over (42881 cleared kGettingOnOffMount, Dismount 37906's own gate,
// and its pair clip ended): forced off sooner, 40352's exit is refused and its graph stays in the get-on pose (mounts.md).
bool MountService::HoldsRideOn(uint32_t aMountId, uint32_t aMountFormId) const noexcept
{
    if (m_boardedMount == aMountId)
        return false; // a passenger: the driver's seat is the other one
    return RiddenMount() == aMountId || m_refusedRide ||
           (aMountFormId && m_actorBridge.GetActorMount(m_playerBridge.GetPlayerFormId()) == aMountFormId);
}

void MountService::OnLock(const LockChangedEvent& acEvent) noexcept
{
    if (acEvent.Entry.Kind != Payloads::Lock::kRide || acEvent.Actor != acEvent.Entry.Starter)
        return;
    const uint32_t cMountId = acEvent.Entry.With;
    if (acEvent.Set)
    {
        const bool cMine = m_world.GetActorIndex().BySession<LocalComponent>(acEvent.Entry.Starter) != entt::null;
        const bool cMoved = MoveMount(cMountId, cMine, true);
        if (cMine && (!cMoved || !m_rides.contains(acEvent.Entry.Starter)))
        {
            m_rides.erase(acEvent.Entry.Starter);
            if (m_transport.IsConnected())
            {
                LockEndRequest end;
                end.Kind = Payloads::Lock::kRide;
                end.Starter = acEvent.Entry.Starter;
                m_transport.Send(end);
            }
        }
        return;
    }
    (void)MoveMount(cMountId, m_world.IsHosting(), false);
    m_rides.erase(acEvent.Entry.Starter);
}

void MountService::OnLockRefused(const NotifyLockRefused& acMessage) noexcept
{
    if (acMessage.Kind != Payloads::Lock::kRide)
        return;
    m_rides.erase(acMessage.Starter);
    if (acMessage.Starter == m_characters.CharacterId())
    {
        spdlog::info("Ride on {:X} refused: our player gets off", acMessage.Partner);
        m_refusedRide = true;
        m_pairEnded = false;
    }
}

bool MountService::MoveMount(uint32_t aMountId, bool aMine, bool aForRide) noexcept
{
    const entt::entity cEntity = m_world.GetActorIndex().BySession<FormIdComponent>(aMountId);
    if (cEntity == entt::null)
        return !aMine || !aForRide;
    const uint32_t cFormId = m_world.get<FormIdComponent>(cEntity).Id;
    const bool cWasMine = m_world.all_of<LocalComponent>(cEntity);
    if (aMine)
        return cWasMine || m_characters.TakeOwnership(cFormId, aMountId, cEntity, aForRide);
    if (cWasMine)
        m_characters.GiveUpOwnership(cEntity, aMountId, cFormId);
    else if (auto* pInterpolation = m_world.try_get<InterpolationComponent>(cEntity))
        pInterpolation->RestartTick = 0; // another owner's clock from here
    return true;
}

void MountService::EndRefusedRide() noexcept
{
    if (!m_refusedRide)
        return;
    if (m_playerBridge.IsPlayerGettingOnOffMount())
    {
        if (!m_pairEnded)
            m_pairEnded = m_playerBridge.PlayerEndsMountPair();
        return;
    }
    m_refusedRide = false;
    if (!m_playerBridge.IsPlayerMounted())
        return;
    spdlog::info("Refused ride: our player's get-on is over, off it now");
    m_playerBridge.PlayerStopRiding();
}

void MountService::ReleaseAll() noexcept
{
    const auto cMounts = m_mountPersistence;
    for (const auto& [cFormId, cPersistent] : cMounts)
        ReleaseMount(cFormId);
}

void MountService::Clear() noexcept
{
    m_rides.clear();
    m_partyMounts.clear();
    m_pendingRides.clear();
    m_boardedMount = 0;
    m_boardingMount = 0;
    m_refusedRide = false;
    m_heldRides.clear();
    m_dueRides.clear();
    m_drivers.clear();
}

// A late joiner hears who rides what right after the spawns, which can still be loading.
void MountService::LinkPendingRides(uint32_t aSessionId) noexcept
{
    std::vector<NotifyMount> rides;
    for (const auto& [cMount, cRider] : m_pendingRides)
        if (cMount == aSessionId || cRider == aSessionId)
        {
            auto& ride = rides.emplace_back();
            ride.MountId = cMount;
            ride.RiderId = cRider;
        }
    for (const auto& cRide : rides)
        OnNotifyMount(cRide);
}

void MountService::OnMountEvent(const MountEvent& acEvent) noexcept
{
    // Ours only: a copy getting on its mount replays its owner's.
    const auto cRider = m_actorBridge.Own(acEvent.RiderID);
    const auto cRiderId = Utils::GetSessionIdByFormId(acEvent.RiderID);
    const auto cMountId = Utils::GetSessionIdByFormId(acEvent.MountID);
    if (!cRider || !cRiderId || !cMountId)
        return;
    // A get-on the engine retried (37905 again, mounts.md), its ride asked for already: the other games seat its copy again.
    if (const auto cRide = m_rides.find(*cRiderId); cRide != m_rides.end() && cRide->second == *cMountId)
    {
        MountRequest again;
        again.RiderId = *cRiderId;
        again.MountId = *cMountId;
        m_transport.Send(again);
        return;
    }
    if (!m_transport.IsConnected())
        return;
    LockRequest request;
    request.Kind = Payloads::Lock::kRide;
    request.Starter = *cRiderId;
    request.Partner = *cMountId;
    request.Tick = m_world.GetTick();
    m_transport.Send(request);
    m_rides[*cRiderId] = *cMountId;
    if (acEvent.RiderID == m_playerBridge.GetPlayerFormId())
    {
        m_refusedRide = false;
        m_partyMounts.insert(*cMountId);
        m_drivers[*cMountId] = *cRiderId;
        KeepMount(acEvent.MountID);
    }
}

void MountService::OnNotifyMount(const NotifyMount& acMessage) noexcept
{
    m_pendingRides.erase(acMessage.MountId);
    m_heldRides.erase(acMessage.MountId);
    m_drivers[acMessage.MountId] = acMessage.RiderId;
    if (m_world.GetActorIndex().BySession<PlayerComponent>(acMessage.RiderId) != entt::null)
        m_partyMounts.insert(acMessage.MountId);
    const auto& actors = m_world.GetActorIndex();
    if (actors.BySession<LocalComponent>(acMessage.RiderId) != entt::null)
        return;

    const auto cRider = actors.BySession<RemoteComponent, FormIdComponent>(acMessage.RiderId);
    if (cRider == entt::null)
    {
        spdlog::info("Rider {:X} of {:X} has no copy yet", acMessage.RiderId, acMessage.MountId);
        m_pendingRides[acMessage.MountId] = acMessage.RiderId;
        return;
    }

    const uint32_t cRiderFormId = m_world.get<FormIdComponent>(cRider).Id;

    uint32_t mountFormId = 0;
    if (const auto cMount = actors.BySession<FormIdComponent>(acMessage.MountId); cMount != entt::null)
    {
        mountFormId = m_world.get<FormIdComponent>(cMount).Id;
        if (m_partyMounts.contains(acMessage.MountId))
            KeepMount(mountFormId);
    }

    spdlog::info("Ride {:X} on {:X}: its copy {:X} on {:X}, sit {}", acMessage.RiderId, acMessage.MountId, cRiderFormId, mountFormId,
                 m_actorBridge.GetActorSitState(cRiderFormId));
    if (!mountFormId)
        m_pendingRides[acMessage.MountId] = acMessage.RiderId;
    else if (cRiderFormId && m_actorBridge.GetActorMount(cRiderFormId) == mountFormId)
        m_actorBridge.ActorHoldMount(cRiderFormId, mountFormId); // a passenger driving now, seated already
    // Our player's own ride on it unanswered, refused and not over, or still on it: a second link breaks its get-on for
    // good, or ours links over it (mounts.md). Linked once our player is off.
    else if (cRiderFormId && HoldsRideOn(acMessage.MountId, mountFormId))
        m_heldRides[acMessage.MountId] = acMessage.RiderId;
    else if (const auto cCopy = m_actorBridge.Copy(cRiderFormId))
        m_actorBridge.ActorPutOnMount(*cCopy, mountFormId);
    else if (cRiderFormId)
        spdlog::debug("Ride {:X}: rider {:X} is not a copy, not put on {:X}", acMessage.RiderId, cRiderFormId, mountFormId);
}

// A boarding the host refused (HostRides::OnBoard): ours gets off, the horse stays a copy here.
void MountService::OnNotifyMountRefused(const NotifyMountRefused& acMessage) noexcept
{
    spdlog::info("Board on {:X} refused (aboard {:X}): our player gets off", acMessage.MountId, m_boardedMount);
    if (m_boardingMount == acMessage.MountId)
    {
        m_boardingMount = 0; // asked only: never seated
        return;
    }
    if (m_boardedMount != acMessage.MountId)
        return;
    LeaveBoard();
    m_playerBridge.PlayerStopRiding();
}

void MountService::OnBoardEvent(const BoardEvent& acEvent) noexcept
{
    if (acEvent.RiderId != m_playerBridge.GetPlayerFormId() || RiddenMount() || m_boardedMount || m_boardingMount || !m_characters.CharacterId())
    {
        spdlog::info("Board {:X}: not now (riding {:X}, aboard {:X})", acEvent.MountId, RiddenMount(), m_boardedMount);
        return;
    }
    if (const auto cEntity = m_world.GetActorIndex().ByForm<RemoteComponent>(acEvent.MountId); cEntity != entt::null)
    {
        const uint32_t cMount = m_world.get<RemoteComponent>(cEntity).Id;
        // Only a horse a party player drives: an NPC's stays refused, as in Skyrim (37864).
        if (!m_drivers.contains(cMount) || !m_partyMounts.contains(cMount))
        {
            spdlog::info("Board {:X}: no party player drives it", acEvent.MountId);
            return;
        }
        // Seated once the host says yes (NotifyBoard): nothing to undo on a refusal.
        spdlog::info("Board {:X}: asking the host", acEvent.MountId);
        m_boardingMount = cMount;
        BoardRequest request;
        request.RiderId = m_characters.CharacterId();
        request.MountId = cMount;
        m_transport.Send(request);
        return;
    }
    spdlog::info("Board {:X}: not a copy here", acEvent.MountId);
}

// The host gave our player a seat: seated at once by the engine's quick get-on (PutActorOnMountQuick, no paired
// clip: player-mount.md), its copies by its Ride part.
void MountService::OnNotifyBoard(const NotifyBoard& acMessage) noexcept
{
    if (acMessage.RiderId != m_characters.CharacterId() || acMessage.MountId != std::exchange(m_boardingMount, 0u))
        return;
    const uint32_t cMount = m_characters.FormOfSession(acMessage.MountId);
    const auto cCopy = m_actorBridge.Copy(cMount);
    // On another horse meanwhile (its own ride): the seat goes back, PutOnMount would take it off that one.
    if (!cCopy || RiddenMount() || m_playerBridge.IsPlayerMounted() || !m_playerBridge.PlayerSitOnMountQuick(*cCopy))
    {
        spdlog::info("Board {:X}: not a copy, riding {:X}, or the engine's quick get-on refused (41530)", cMount, RiddenMount());
        UnboardRequest unboard;
        unboard.RiderId = m_characters.CharacterId();
        unboard.MountId = acMessage.MountId;
        m_transport.Send(unboard);
        return;
    }
    spdlog::info("Board {:X}: on as a passenger", cMount);
    m_boardedMount = acMessage.MountId;
    m_world.ctx().at<CopyRecords>().Declare(m_characters.CharacterId(), RecordKind::kRide, Wire::ToBytes(RidePart{m_world.GetFrameTick(), m_boardedMount}));
}

// Our player is no passenger now (off, or driving it): its copies stop being seated by its Ride part.
void MountService::LeaveBoard() noexcept
{
    m_boardedMount = 0;
    if (m_characters.CharacterId())
        m_world.ctx().at<CopyRecords>().Declare(m_characters.CharacterId(), RecordKind::kRide, Wire::ToBytes(RidePart{m_world.GetFrameTick(), 0}));
}

// A passenger's copy seated on its horse once both are here (R5) and its stream reached its owner's quick get-on;
// Ride{0} leaves getting off to NotifyUnboard.
std::vector<uint32_t> MountService::ApplyRide(uint32_t aId, const std::string& acBytes) noexcept
{
    m_dueRides.erase(aId);
    RidePart part;
    const uint32_t cRider = m_characters.FormOfSession(aId);
    const auto cCopy = m_actorBridge.Copy(cRider);
    if (!Wire::FromBytes(acBytes, part) || !part.Mount || !cCopy)
        return {};
    const uint32_t cMount = m_characters.FormOfSession(part.Mount);
    if (!cMount)
        return {part.Mount};
    // After its driver: the horse's one slot names the first rider linked (12074), so a joiner hearing the
    // passenger's spawn before the ride would have the horse name the passenger.
    const auto cDriver = m_drivers.find(part.Mount);
    if (cDriver == m_drivers.end() || m_actorBridge.GetActorMount(m_characters.FormOfSession(cDriver->second)) != cMount)
    {
        m_dueRides.insert(aId);
        return {};
    }
    // Linked at once: its capsule collides with nothing until seated (GettingOnMount); unlinked, stepped toward its
    // owner on the saddle, it pushed the horse (player-mount.md).
    if (m_actorBridge.GetActorMount(cRider) != cMount)
        m_actorBridge.ActorPutOnMount(*cCopy, cMount);
    const auto cPlayback = m_world.GetGraphStreams().StreamPlayback(cRider);
    if (!ActorStateRules::Due(cPlayback.has_value(), cPlayback.value_or(0), part.Tick))
    {
        m_dueRides.insert(aId); // sat on the saddle before its graph's HorseEnterInstant, it stood there (the duo)
        return {};
    }
    // Seated by 41533 even at sit state 3 (its stream's HorseEnterInstant): SeatRider puts the REFRSyncController
    // (20318) that carries its reference; without it the reference stayed where it got on (the duo).
    m_actorBridge.ActorSeatOnMount(*cCopy, cMount);
    return {};
}

void MountService::OnNotifyUnboard(const NotifyUnboard& acMessage) noexcept
{
    // Its owner is off a horse that stays ridden: its copy gets off too, if no exit clip took it off already.
    const uint32_t cRider = m_characters.FormOfSession(acMessage.RiderId);
    const uint32_t cMount = m_characters.FormOfSession(acMessage.MountId);
    spdlog::info("Unboard {:X}: its copy on {:X}, sit state {}", cRider, m_actorBridge.GetActorMount(cRider), m_actorBridge.GetActorSitState(cRider));
    if (const auto cCopy = m_actorBridge.Copy(cRider); cCopy && m_actorBridge.GetActorMount(cRider) == cMount)
        m_actorBridge.ActorEndRide(*cCopy);
}

void MountService::KeepDriverOn(const DismountEvent& acEvent) noexcept
{
    if (!acEvent.MountId)
        return;
    const uint32_t cMount = Utils::GetSessionIdByFormId(acEvent.MountId).value_or(0);
    const auto cDriver = m_drivers.find(cMount);
    if (cDriver == m_drivers.end())
        return;
    const uint32_t cDriverForm = m_characters.FormOfSession(cDriver->second);
    if (!cDriverForm || cDriverForm == acEvent.RiderId || m_actorBridge.GetActorMount(cDriverForm) != acEvent.MountId)
        return;
    m_actorBridge.ActorHoldMount(cDriverForm, acEvent.MountId);
    // A copy's exit on a horse our player drives now: the horse was left in that pair, which nobody here ends.
    if (acEvent.Copy && cDriverForm == m_playerBridge.GetPlayerFormId())
        m_actorBridge.ActorEndMountPair(acEvent.MountId);
}

// The ride of one of this game's actors ended (any path): the host takes its mount back.
void MountService::OnDismountEvent(const DismountEvent& acEvent) noexcept
{
    KeepDriverOn(acEvent);
    if (acEvent.Copy)
        return;
    if (acEvent.RiderId == m_playerBridge.GetPlayerFormId() && m_boardedMount)
    {
        UnboardRequest unboard;
        unboard.RiderId = m_characters.CharacterId();
        unboard.MountId = m_boardedMount;
        LeaveBoard();
        m_transport.Send(unboard);
        return;
    }
    const auto ride = m_rides.extract(Utils::GetSessionIdByFormId(acEvent.RiderId).value_or(0));
    if (ride.empty())
        return;
    DismountRequest request;
    request.RiderId = ride.key();
    request.MountId = ride.mapped();
    request.Whereabouts = m_characters.ReadWhereabouts(m_characters.FormOfSession(request.MountId));
    // The ride's end told, then Busy cleared: the horse is the host's again. Unsent graph ops go first.
    m_world.ctx().at<GraphStreamService>().Send();
    m_transport.Send(request);
    LockEndRequest end;
    end.Kind = Payloads::Lock::kRide;
    end.Starter = ride.key();
    m_transport.Send(end);
}

void MountService::OnNotifyDismount(const NotifyDismount& acMessage) noexcept
{
    m_partyMounts.erase(acMessage.MountId);
    m_heldRides.erase(acMessage.MountId);
    m_pendingRides.erase(acMessage.MountId);
    m_drivers.erase(acMessage.MountId);
    // The ride our player sat along on is over: off it, with its driver.
    if (m_boardedMount == acMessage.MountId)
    {
        LeaveBoard();
        m_playerBridge.PlayerStopRiding();
    }
    // Its owner's ride ended: a copy rider still seated gets off now (its owner's ride ended with no exit clip).
    if (const auto cRider = m_world.GetActorIndex().BySession<RemoteComponent, FormIdComponent>(acMessage.RiderId); cRider != entt::null)
    {
        const uint32_t cRiderFormId = m_world.get<FormIdComponent>(cRider).Id;
        if (const auto cCopy = m_actorBridge.Copy(cRiderFormId))
            m_actorBridge.ActorEndRide(*cCopy);
        else
            spdlog::debug("Dismount {:X}: rider {:X} is not a copy, its ride not ended", acMessage.MountId, cRiderFormId);
    }
    // Its owner (the host, given back: HoldService) keeps it as it would.
    const uint32_t cMountFormId = m_characters.FormOfSession(acMessage.MountId);
    if (cMountFormId)
        ReleaseMount(cMountFormId);
    // A guest's ride over, the horse the host's game's again (taken back as its hold ended): put where its rider left
    // it, out of the exit pair the host's game never saw end (its PairEnd came after the take, mounts.md).
    if (cMountFormId && m_world.IsHosting() && acMessage.Whereabouts.Where == ActorWhereabouts::State::kPlaced)
    {
        m_characters.PlaceAt(cMountFormId, acMessage.Whereabouts);
        m_actorBridge.ActorEndMountPair(cMountFormId);
    }
    // A ride of ours the host ended (its rider removed): the host takes the horse back itself.
    if (const auto cRide = m_rides.find(acMessage.RiderId); cRide != m_rides.end() && cRide->second == acMessage.MountId)
        m_rides.erase(cRide);
    // Our player's ride ended by the host's word with our player still on it (this game could not take the horse:
    // HostHolds::OnEnded): off it too. Off already in a dismount of its own.
    if (acMessage.RiderId == m_characters.CharacterId() && cMountFormId && m_actorBridge.GetActorMount(m_playerBridge.GetPlayerFormId()) == cMountFormId)
    {
        m_refusedRide = true;
        m_pairEnded = false;
        EndRefusedRide();
    }
}

void MountService::CarryMountTo(uint32_t aCellId, const glm::vec3& acPosition) noexcept
{
    if (const auto cEntity = m_world.GetActorIndex().BySession<LocalComponent, FormIdComponent>(RiddenMount()); RiddenMount() && cEntity != entt::null)
    {
        const uint32_t cFormId = m_world.get<FormIdComponent>(cEntity).Id;
        m_actorBridge.MoveActorTo(cFormId, aCellId, acPosition.x, acPosition.y, acPosition.z);
    }
}

void MountService::KeepMount(uint32_t aFormId) noexcept
{
    const bool cWasPersistent = m_actorBridge.SetActorPersistent(aFormId);
    m_mountPersistence.try_emplace(aFormId, cWasPersistent);
}

void MountService::ReleaseMount(uint32_t aFormId) noexcept
{
    if (const auto it = m_mountPersistence.find(aFormId); it != m_mountPersistence.end())
    {
        m_actorBridge.SetActorPersistent(aFormId, it->second);
        m_mountPersistence.erase(it);
    }
}
