#include <copy/HandOver/ClaimService.h>
#include <animation/ActionClaims.h>

#include <ports/IActorBridge.h>
#include <core/FormIdComponent.h>
#include <movement/InterpolationComponent.h>
#include <core/LocalComponent.h>
#include <core/RemoteComponent.h>
#include <core/DisconnectedEvent.h>
#include <core/UpdateEvent.h>
#include <animation/GraphStream.h>
#include <Structs/CharacterMessages.h>
#include <characters/CharacterService.h>
#include <core/TransportService.h>
#include <core/SessionIds.h>
#include <core/World.h>
#include <animation/GraphStreamService.h>

namespace
{
constexpr uint64_t cUnheardClaimMs = 5000; // a give-back asked before its claim was heard waits this long for it
constexpr uint64_t cStalledMs = 3000;      // a graph that stops updating: given back through its last recorded update

std::vector<uint32_t> MemberIds(const Payloads::Claim& acClaim)
{
    std::vector<uint32_t> ids;
    ids.reserve(acClaim.Members.size());
    for (const auto& cMember : acClaim.Members)
        ids.push_back(cMember.ActorId);
    return ids;
}
} // namespace

ClaimService::ClaimService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, IActorBridge& aActorBridge) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
    , m_actorBridge(aActorBridge)
{
    Listen<NotifyClaim, &ClaimService::OnClaim>(m_connections, aDispatcher, this);
    Listen<NotifyClaimRefused, &ClaimService::OnRefused>(m_connections, aDispatcher, this);
    Listen<NotifyActorGiveBack, &ClaimService::OnGiveBack>(m_connections, aDispatcher, this);
    Listen<UpdateEvent, &ClaimService::OnUpdate>(m_connections, aDispatcher, this);
    Listen<DisconnectedEvent, &ClaimService::OnDisconnected>(m_connections, aDispatcher, this);
}

entt::entity ClaimService::EntityOf(uint32_t aSessionId) const noexcept
{
    return m_world.GetActorIndex().BySession<FormIdComponent>(aSessionId);
}

ClaimService::~ClaimService() noexcept
{
    for (const auto& pRecord : m_leases)
    {
        pRecord->pClaims = nullptr;
        pRecord->Current = Lease::State::kEnded;
    }
}

bool ClaimService::HeldIn(uint32_t aSessionId, uint32_t aClaimId) const noexcept
{
    const auto cHeld = m_held.find(aSessionId);
    return cHeld != m_held.end() && cHeld->second.ClaimId == aClaimId;
}

// Let go: held, its members go back now; pending, once the host's word comes.
void Lease::Drop() noexcept
{
    if (!m_pRecord)
        return;
    m_pRecord->Dropped = true;
    if (m_pRecord->pClaims && m_pRecord->Current == State::kHeld && !m_pRecord->Returning)
        m_pRecord->pClaims->Return(*m_pRecord);
    m_pRecord.reset();
}

Lease ClaimService::Borrow(uint8_t aKind, const OwnedActor& acFor, uint64_t aTick, std::vector<Lease::Target> aTargets) noexcept
{
    const auto cForId = ForId(acFor);
    if (!cForId)
        return {};
    // The same action again while its lease is still held by its feature (a second swing in a running pair): the
    // first lease covers it.
    const bool cRepeat = std::ranges::any_of(m_leases, [&](const LeaseRecord& acpRecord) {
        return !acpRecord->Dropped && !acpRecord->Forgotten && acpRecord->Kind == aKind && acpRecord->ForId == *cForId &&
               std::ranges::equal(acpRecord->Targets, aTargets, {}, &Lease::Target::SessionId, &Lease::Target::SessionId);
    });
    if (cRepeat)
        return {};
    auto pRecord = std::make_shared<Lease::Record>();
    pRecord->pClaims = this;
    pRecord->Kind = aKind;
    pRecord->ForId = *cForId;
    pRecord->Tick = aTick;
    pRecord->Targets = std::move(aTargets);
    m_leases.push_back(pRecord);
    Ask(*pRecord);
    return Lease(std::move(pRecord));
}

void ClaimService::Ask(const Lease::Record& acRecord) noexcept
{
    ClaimRequest request;
    request.Kind = acRecord.Kind;
    request.ForId = acRecord.ForId;
    request.Tick = acRecord.Tick;
    for (const auto& cMember : acRecord.Targets)
        request.Members.push_back({cMember.SessionId, cMember.Take});
    m_transport.Send(request);
}

void Lease::AskAgain() const noexcept
{
    const State cState = GetState();
    if ((cState == State::kPending || cState == State::kHeld) && m_pRecord->pClaims)
        m_pRecord->pClaims->Ask(*m_pRecord);
}

Lease ClaimService::Adopt(uint8_t aKind, const OwnedActor& acFor) noexcept
{
    const auto cForId = ForId(acFor);
    const auto cRecord = std::ranges::find_if(m_leases, [&](const LeaseRecord& acpRecord) {
        return cForId && acpRecord->Unasked && acpRecord->Current == Lease::State::kHeld && acpRecord->Kind == aKind && acpRecord->ForId == *cForId;
    });
    if (cRecord == m_leases.end())
        return {};
    (*cRecord)->Unasked = false;
    return Lease(*cRecord);
}

std::optional<uint32_t> ClaimService::ForId(const OwnedActor& acFor) const noexcept
{
    // An actor in no session has nothing to claim for.
    const auto cForId = Utils::GetSessionIdByFormId(acFor.FormId());
    if (!m_transport.IsConnected() || !cForId)
        return std::nullopt;
    // Its session id is this actor's, not a copy's the engine gave the same form id after.
    const entt::entity cFor = EntityOf(*cForId);
    if (cFor == entt::null || !m_world.all_of<LocalComponent, FormIdComponent>(cFor) || m_world.get<FormIdComponent>(cFor).Id != acFor.FormId())
        return std::nullopt;
    return cForId;
}

std::vector<ClaimService::LeaseRecord>::iterator ClaimService::LeaseOf(const Payloads::Claim& acClaim) noexcept
{
    return std::ranges::find_if(m_leases, [&](const LeaseRecord& acpRecord) {
        return acpRecord->Current == Lease::State::kPending && acpRecord->Kind == acClaim.Kind && acpRecord->ForId == acClaim.ForId &&
               acpRecord->Tick == acClaim.Tick;
    });
}

void ClaimService::OnRefused(const NotifyClaimRefused& acMessage) noexcept
{
    m_world.GetActionClaims().Set(acMessage.ForId, {acMessage.Tick, 0, MemberIds(acMessage), false, acMessage.Kind});
    const auto cLease = LeaseOf(acMessage);
    if (cLease == m_leases.end())
        return;
    (*cLease)->Current = Lease::State::kRefused;
    (*cLease)->Reason = acMessage.Reason;
    m_leases.erase(cLease);
}

// Held: its members taken just before (TakeMember). Let go meanwhile: back at once. Asked by nobody here (a passenger
// handed the reins): kept for its feature to adopt.
void ClaimService::OnLeaseHeld(const NotifyClaim& acMessage) noexcept
{
    auto cLease = LeaseOf(acMessage);
    if (cLease == m_leases.end())
    {
        auto pRecord = std::make_shared<Lease::Record>();
        pRecord->pClaims = this;
        pRecord->Kind = acMessage.Kind;
        pRecord->ForId = acMessage.ForId;
        pRecord->Tick = acMessage.Tick;
        for (const auto& cMember : acMessage.Members)
            pRecord->Targets.push_back({cMember.ActorId, cMember.Take});
        pRecord->Unasked = true;
        m_leases.push_back(std::move(pRecord));
        cLease = std::prev(m_leases.end());
    }
    Lease::Record& record = **cLease;
    record.Current = Lease::State::kHeld;
    record.ClaimId = acMessage.ClaimId;
    const auto cToTake = [](const Lease::Target& acMember) { return acMember.Take; };
    record.Taken = std::ranges::any_of(record.Targets, cToTake) &&
                   std::ranges::all_of(record.Targets, [&](const Lease::Target& acMember) { return !acMember.Take || HeldIn(acMember.SessionId, record.ClaimId); });
    if (record.Dropped)
        Return(record);
}

// Its acting actor left this game before the host's word: nothing here to simulate its members, so each goes back
// by the claim's own id and the lease ends.
void ClaimService::OnLeaseOrphaned(const NotifyClaim& acMessage) noexcept
{
    const auto cLease = LeaseOf(acMessage);
    if (cLease == m_leases.end())
        return;
    spdlog::warn("Claim {} for {:X}: its actor left this game, given back", acMessage.ClaimId, acMessage.ForId);
    for (const auto& cMember : acMessage.Members)
    {
        ActorGiveBackRequest request;
        request.ActorId = cMember.ActorId;
        request.ClaimId = acMessage.ClaimId;
        m_transport.Send(request);
    }
    (*cLease)->Current = Lease::State::kEnded;
    m_leases.erase(cLease);
}

// Each member still held under this lease's claim goes back, its feature's message before the first: one in a newer
// claim, or back already, is left alone.
void ClaimService::Return(Lease::Record& aRecord) noexcept
{
    aRecord.Returning = true;
    for (const auto& cMember : aRecord.Targets)
        ReturnMember(aRecord, cMember);
}

// Locks at once; a taken member after its next update, or at once if dead (its graph's last ops are its death's).
void ClaimService::ReturnMember(Lease::Record& aRecord, const Lease::Target& acMember) noexcept
{
    if (!HeldIn(acMember.SessionId, aRecord.ClaimId))
        return;
    // Its own take, not the lease's: one member gone before the grant leaves the others taken.
    const bool cTaken = acMember.Take && m_held.at(acMember.SessionId).Took;
    const uint32_t cFormId = Utils::GetFormIdBySessionId(acMember.SessionId);
    GiveBack(acMember.SessionId, !cTaken || (cFormId && m_actorBridge.IsActorDead(cFormId)), std::exchange(aRecord.Before, {}));
}

void Lease::Release(uint32_t aSessionId) const noexcept
{
    if (!m_pRecord || !m_pRecord->pClaims || m_pRecord->Current != State::kHeld || m_pRecord->Returning)
        return;
    auto& targets = m_pRecord->Targets;
    const auto cMember = std::ranges::find(targets, aSessionId, &Target::SessionId);
    if (cMember == targets.end())
        return;
    const Target cTarget = *cMember;
    targets.erase(cMember); // given back once: the lease's own return leaves it alone
    m_pRecord->pClaims->ReturnMember(*m_pRecord, cTarget);
}

void ClaimService::OnClaim(const NotifyClaim& acMessage) noexcept
{
    m_world.GetActionClaims().Set(acMessage.ForId, {acMessage.Tick, acMessage.ClaimId, MemberIds(acMessage), true, acMessage.Kind});
    const entt::entity cFor = EntityOf(acMessage.ForId);
    const bool cOurs = cFor != entt::null && m_world.all_of<LocalComponent>(cFor);
    for (const auto& cMember : acMessage.Members)
    {
        if (cOurs)
        {
            TakeMember(cMember, acMessage);
            continue;
        }
        // Another game's (a passenger driving on): ours to give back no longer, a taken one a copy here.
        m_held.erase(cMember.ActorId);
        std::erase_if(m_giveBacks, [&](const Pending& acPending) { return acPending.SessionId == cMember.ActorId; });
        const entt::entity cEntity = EntityOf(cMember.ActorId);
        if (cMember.Take && cEntity != entt::null && m_world.all_of<LocalComponent>(cEntity))
            m_world.GetCharacterService().GiveUpOwnership(cEntity, cMember.ActorId, m_world.get<FormIdComponent>(cEntity).Id);
        else if (auto* pInterpolation = cEntity != entt::null && cMember.Take ? m_world.try_get<InterpolationComponent>(cEntity) : nullptr)
            pInterpolation->RestartTick = 0; // another owner's clock from here
    }
    if (cOurs)
        return OnLeaseHeld(acMessage);
    OnLeaseOrphaned(acMessage);
    // A member passed on to another game's claim (a passenger driving on): a lease of ours that held it ends.
    std::erase_if(m_leases, [&](const LeaseRecord& acpRecord) {
        const bool cPassed = acpRecord->ClaimId && acpRecord->ClaimId != acMessage.ClaimId && std::ranges::any_of(acpRecord->Targets, [&](const Lease::Target& acTarget) {
            return std::ranges::find(acMessage.Members, acTarget.SessionId, &Payloads::ClaimMember::ActorId) != acMessage.Members.end();
        });
        if (cPassed)
            acpRecord->Current = Lease::State::kEnded;
        return cPassed;
    });
}

void ClaimService::TakeMember(const Payloads::ClaimMember& acMember, const NotifyClaim& acClaim) noexcept
{
    Held& held = m_held[acMember.ActorId];
    held.ClaimId = acClaim.ClaimId;
    for (Pending& pending : m_giveBacks)
        if (pending.SessionId == acMember.ActorId && !pending.ClaimId)
            pending.ClaimId = acClaim.ClaimId;
    if (!acMember.Take)
        return; // locked: busy, its owner's still
    const entt::entity cEntity = EntityOf(acMember.ActorId);
    if (cEntity == entt::null)
    {
        // Gone from this game since it asked (a cell change): back at once, nobody left to simulate it here.
        spdlog::warn("Claim {} of {:X}: not on this game, given back", acClaim.ClaimId, acMember.ActorId);
        GiveBack(acMember.ActorId, true);
        m_held.erase(acMember.ActorId);
        return;
    }
    if (!m_world.all_of<RemoteComponent>(cEntity))
        return; // ours already (the host's own ride)
    const uint32_t cFormId = m_world.get<FormIdComponent>(cEntity).Id;
    // A blow its copy's clip struck before the grant counted under the copy's hold: it runs here now (40036).
    held.Took = m_world.GetCharacterService().TakeOwnership(cFormId, acMember.ActorId, cEntity, true);
    if (held.Took)
    {
        // A give-back asked before this claim came: this game's actor to read from now.
        const auto cUpdates = m_world.GetGraphStreams().Updates(cFormId);
        for (Pending& pending : m_giveBacks)
            if (pending.SessionId == acMember.ActorId && !pending.FormId)
            {
                pending.FormId = cFormId;
                pending.Since = cUpdates ? cUpdates->Count : 0;
            }
        return;
    }
    // Not takeable here (a player's summon): back at once.
    spdlog::warn("Claim {} of {:X}: this game cannot take it, given back", acClaim.ClaimId, cFormId);
    GiveBack(acMember.ActorId, true);
    m_held.erase(acMember.ActorId);
}

void ClaimService::GiveBack(uint32_t aSessionId, bool aNow, std::function<void()> aBefore) noexcept
{
    const entt::entity cEntity = EntityOf(aSessionId);
    const uint32_t cFormId = cEntity != entt::null && m_world.all_of<LocalComponent>(cEntity) ? m_world.get<FormIdComponent>(cEntity).Id : 0;
    const auto cUpdates = cFormId ? m_world.GetGraphStreams().Updates(cFormId) : std::nullopt;
    const auto cHeld = m_held.find(aSessionId);
    m_giveBacks.push_back({aSessionId, cHeld != m_held.end() ? cHeld->second.ClaimId : 0, m_world.GetTick(), cFormId,
                           cUpdates ? cUpdates->Count : 0, aNow, false, std::move(aBefore)});
    if (aNow)
        RunGiveBacks();
}

void ClaimService::RunGiveBacks() noexcept
{
    std::vector<Pending> due;
    std::erase_if(m_giveBacks, [&](Pending& aPending) {
        if (!aPending.ClaimId)
        {
            if (m_world.GetTick() < aPending.Asked + cUnheardClaimMs)
                return false;
            spdlog::info("Give-back of {:X}: its claim never came", aPending.SessionId);
            return true;
        }
        const auto cUpdates = aPending.FormId ? m_world.GetGraphStreams().Updates(aPending.FormId) : std::nullopt;
        const bool cStalled = m_world.GetTick() >= aPending.Asked + cStalledMs;
        if (!aPending.Now && (!aPending.Waited || (cUpdates && cUpdates->Count <= aPending.Since && !cStalled)))
            return false;
        due.push_back(std::move(aPending));
        return true;
    });
    for (const Pending& pending : due)
    {
        const auto cUpdates = pending.FormId ? m_world.GetGraphStreams().Updates(pending.FormId) : std::nullopt;
        ActorGiveBackRequest request;
        request.ActorId = pending.SessionId;
        request.ClaimId = pending.ClaimId;
        // Giving it up drops its unsent ops: they go first, the give-back's tick their last update (copies take it then).
        request.Tick = cUpdates ? cUpdates->LastTick : 0;
        if (pending.FormId)
            request.Whereabouts = m_world.GetCharacterService().ReadWhereabouts(pending.FormId);
        m_world.ctx().at<GraphStreamService>().Send();
        if (pending.Before)
            pending.Before();
        m_transport.Send(request);
    }
}

void ClaimService::OnGiveBack(const NotifyActorGiveBack& acMessage) noexcept
{
    if (acMessage.Ended)
    {
        m_world.GetActionClaims().End(acMessage.ClaimId);
        std::erase_if(m_leases, [&](const LeaseRecord& acpRecord) {
            if (!acpRecord->ClaimId || acpRecord->ClaimId != acMessage.ClaimId)
                return false;
            acpRecord->Current = Lease::State::kEnded;
            return true;
        });
    }
    const auto cHeld = m_held.find(acMessage.ActorId);
    const bool cTook = cHeld != m_held.end() && cHeld->second.Took;
    if (cHeld != m_held.end())
        m_held.erase(cHeld);
    std::erase_if(m_giveBacks, [&](const Pending& acPending) { return acPending.SessionId == acMessage.ActorId; });
    const entt::entity cEntity = EntityOf(acMessage.ActorId);
    if (cEntity == entt::null)
        return;
    const uint32_t cFormId = m_world.get<FormIdComponent>(cEntity).Id;
    // Taken for the claim: a copy again. A copy here goes where the holder left it (the host's game takes it later).
    if (m_world.all_of<LocalComponent>(cEntity))
    {
        if (cTook)
            m_world.GetCharacterService().GiveUpOwnership(cEntity, acMessage.ActorId, cFormId);
    }
    else if (acMessage.Taken)
    {
        if (auto* pInterpolation = m_world.try_get<InterpolationComponent>(cEntity))
            pInterpolation->RestartTick = 0; // another owner's clock from here
        if (acMessage.Whereabouts.Where == ActorWhereabouts::State::kPlaced)
            m_world.GetCharacterService().FollowOwner(cEntity, cFormId, acMessage.Whereabouts, false);
    }
}

void ClaimService::OnUpdate(const UpdateEvent&) noexcept
{
    RunGiveBacks();
    for (Pending& pending : m_giveBacks)
        pending.Waited = true;
}

void ClaimService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_held.clear();
    m_giveBacks.clear();
    for (const auto& pRecord : m_leases)
        pRecord->Current = Lease::State::kEnded;
    m_leases.clear();
    m_world.GetActionClaims().Clear();
}
