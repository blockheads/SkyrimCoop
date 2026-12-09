#include <copy/HandOver/HoldService.h>
#include <animation/ActionHolds.h>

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
#include <animation/ReplayState.h>
#include <physics/BodyService.h>

namespace
{
constexpr uint64_t cUnheardHoldMs = 5000; // a give-back asked before its hold was heard waits this long for it
constexpr uint64_t cStalledMs = 3000;      // a graph that stops updating: given back through its last recorded update

std::vector<uint32_t> MemberIds(const Payloads::Hold& acHold)
{
    std::vector<uint32_t> ids;
    ids.reserve(acHold.Members.size());
    for (const auto& cMember : acHold.Members)
        ids.push_back(cMember.ActorId);
    return ids;
}
} // namespace

HoldService::HoldService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, IActorBridge& aActorBridge) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
    , m_actorBridge(aActorBridge)
{
    Listen<NotifyHold, &HoldService::OnHold>(m_connections, aDispatcher, this);
    Listen<NotifyHoldRefused, &HoldService::OnRefused>(m_connections, aDispatcher, this);
    Listen<NotifyActorGiveBack, &HoldService::OnGiveBack>(m_connections, aDispatcher, this);
    Listen<UpdateEvent, &HoldService::OnUpdate>(m_connections, aDispatcher, this);
    Listen<DisconnectedEvent, &HoldService::OnDisconnected>(m_connections, aDispatcher, this);
    Listen<NotifyHoldKill, &HoldService::OnHoldKill>(m_connections, aDispatcher, this);
}

entt::entity HoldService::EntityOf(uint32_t aSessionId) const noexcept
{
    return m_world.GetActorIndex().BySession<FormIdComponent>(aSessionId);
}

HoldService::~HoldService() noexcept
{
    for (const auto& pRecord : m_holds)
    {
        pRecord->pHolds = nullptr;
        pRecord->Current = Hold::State::kEnded;
    }
}

bool HoldService::HeldIn(uint32_t aSessionId, uint32_t aHoldId) const noexcept
{
    const auto cHeld = m_held.find(aSessionId);
    return cHeld != m_held.end() && cHeld->second.HoldId == aHoldId;
}

// Let go: held, its members go back now; pending, once the host's word comes.
void Hold::Drop() noexcept
{
    if (!m_pRecord)
        return;
    m_pRecord->Dropped = true;
    if (m_pRecord->pHolds && m_pRecord->Current == State::kHeld && !m_pRecord->Returning)
        m_pRecord->pHolds->LetGo(*m_pRecord);
    m_pRecord.reset();
}

Hold HoldService::Borrow(uint8_t aKind, const OwnedActor& acFor, uint64_t aTick, std::vector<Hold::Target> aTargets) noexcept
{
    const auto cForId = ForId(acFor);
    if (!cForId)
        return {};
    // The same action again while its hold is still held by its feature (a second swing in a running pair): the
    // first hold covers it.
    const bool cRepeat = std::ranges::any_of(m_holds, [&](const HoldRecord& acpRecord) {
        return !acpRecord->Dropped && !acpRecord->Forgotten && acpRecord->Kind == aKind && acpRecord->ForId == *cForId &&
               std::ranges::equal(acpRecord->Targets, aTargets, {}, &Hold::Target::SessionId, &Hold::Target::SessionId);
    });
    if (cRepeat)
        return {};
    auto pRecord = std::make_shared<Hold::Record>();
    pRecord->pHolds = this;
    pRecord->Kind = aKind;
    pRecord->ForId = *cForId;
    pRecord->Tick = aTick;
    pRecord->Targets = std::move(aTargets);
    m_holds.push_back(pRecord);
    Ask(*pRecord);
    return Hold(std::move(pRecord));
}

void HoldService::Ask(const Hold::Record& acRecord) noexcept
{
    HoldRequest request;
    request.Kind = acRecord.Kind;
    request.ForId = acRecord.ForId;
    request.Tick = acRecord.Tick;
    for (const auto& cMember : acRecord.Targets)
        request.Members.push_back({cMember.SessionId, cMember.Take});
    m_transport.Send(request);
}

void Hold::AskAgain() const noexcept
{
    const State cState = GetState();
    if ((cState == State::kPending || cState == State::kHeld) && m_pRecord->pHolds)
        m_pRecord->pHolds->Ask(*m_pRecord);
}

Hold HoldService::Adopt(uint8_t aKind, const OwnedActor& acFor) noexcept
{
    const auto cForId = ForId(acFor);
    const auto cRecord = std::ranges::find_if(m_holds, [&](const HoldRecord& acpRecord) {
        return cForId && acpRecord->Unasked && acpRecord->Current == Hold::State::kHeld && acpRecord->Kind == aKind && acpRecord->ForId == *cForId;
    });
    if (cRecord == m_holds.end())
        return {};
    (*cRecord)->Unasked = false;
    return Hold(*cRecord);
}

std::optional<uint32_t> HoldService::ForId(const OwnedActor& acFor) const noexcept
{
    // An actor in no session has nothing to hold for.
    const auto cForId = Utils::GetSessionIdByFormId(acFor.FormId());
    if (!m_transport.IsConnected() || !cForId)
        return std::nullopt;
    // Its session id is this actor's, not a copy's the engine gave the same form id after.
    const entt::entity cFor = EntityOf(*cForId);
    if (cFor == entt::null || !m_world.all_of<LocalComponent, FormIdComponent>(cFor) || m_world.get<FormIdComponent>(cFor).Id != acFor.FormId())
        return std::nullopt;
    return cForId;
}

std::vector<HoldService::HoldRecord>::iterator HoldService::HoldOf(const Payloads::Hold& acHold) noexcept
{
    return std::ranges::find_if(m_holds, [&](const HoldRecord& acpRecord) {
        return acpRecord->Current == Hold::State::kPending && acpRecord->Kind == acHold.Kind && acpRecord->ForId == acHold.ForId &&
               acpRecord->Tick == acHold.Tick;
    });
}

void HoldService::OnRefused(const NotifyHoldRefused& acMessage) noexcept
{
    m_world.GetActionHolds().Set(acMessage.ForId, {acMessage.Tick, 0, MemberIds(acMessage), false, acMessage.Kind});
    const auto cHold = HoldOf(acMessage);
    if (cHold == m_holds.end())
        return;
    (*cHold)->Current = Hold::State::kRefused;
    (*cHold)->Reason = acMessage.Reason;
    m_holds.erase(cHold);
}

// Held: its members taken just before (TakeMember). Let go meanwhile: back at once. Asked by nobody here (a passenger
// handed the reins): kept for its feature to adopt.
void HoldService::OnHeld(const NotifyHold& acMessage) noexcept
{
    auto cHold = HoldOf(acMessage);
    if (cHold == m_holds.end())
    {
        auto pRecord = std::make_shared<Hold::Record>();
        pRecord->pHolds = this;
        pRecord->Kind = acMessage.Kind;
        pRecord->ForId = acMessage.ForId;
        pRecord->Tick = acMessage.Tick;
        for (const auto& cMember : acMessage.Members)
            pRecord->Targets.push_back({cMember.ActorId, cMember.Take});
        pRecord->Unasked = true;
        m_holds.push_back(std::move(pRecord));
        cHold = std::prev(m_holds.end());
    }
    Hold::Record& record = **cHold;
    record.Current = Hold::State::kHeld;
    record.HoldId = acMessage.HoldId;
    const auto cToTake = [](const Hold::Target& acMember) { return acMember.Take; };
    record.Taken = std::ranges::any_of(record.Targets, cToTake) &&
                   std::ranges::all_of(record.Targets, [&](const Hold::Target& acMember) { return !acMember.Take || HeldIn(acMember.SessionId, record.HoldId); });
    if (record.Dropped)
        return Return(record);
    DiesHere(record, true);
}

void HoldService::DiesHere(const Hold::Record& acRecord, bool aSet) noexcept
{
    for (const auto& cMember : acRecord.Targets)
    {
        const uint32_t cFormId = Utils::GetFormIdBySessionId(cMember.SessionId);
        if (const auto cCopy = cFormId ? m_actorBridge.Copy(cFormId) : std::nullopt)
            m_actorBridge.CopyDiesByItsClip(*cCopy, aSet);
    }
}

void HoldService::RunDeaths(Hold::Record& aRecord) noexcept
{
    for (const auto& cMember : aRecord.Targets)
    {
        const uint32_t cFormId = Utils::GetFormIdBySessionId(cMember.SessionId);
        if (std::ranges::find(aRecord.Killed, cMember.SessionId) != aRecord.Killed.end() || !cFormId || !m_actorBridge.Copy(cFormId) ||
            !m_actorBridge.IsActorDead(cFormId))
            continue;
        aRecord.Killed.push_back(cMember.SessionId);
        HoldKillRequest request;
        request.VictimId = cMember.SessionId;
        request.KillerId = aRecord.ForId;
        m_transport.Send(request);
        m_world.ctx().at<BodyService>().TakeRagdoll(cMember.SessionId, m_world.GetTick());
    }
}

bool HoldService::Settled(const Hold::Record& acRecord) const noexcept
{
    return std::ranges::all_of(acRecord.Killed, [&](uint32_t aSessionId) { return m_world.ctx().at<BodyService>().RagdollSettled(aSessionId); });
}

void HoldService::LetGo(Hold::Record& aRecord) noexcept
{
    RunDeaths(aRecord);
    if (Settled(aRecord))
        Return(aRecord);
}

// Its acting actor left this game before the host's word: nothing here to simulate its members, so each goes back
// by the hold's own id and the hold ends.
void HoldService::OnOrphaned(const NotifyHold& acMessage) noexcept
{
    const auto cHold = HoldOf(acMessage);
    if (cHold == m_holds.end())
        return;
    spdlog::warn("Hold {} for {:X}: its actor left this game, given back", acMessage.HoldId, acMessage.ForId);
    for (const auto& cMember : acMessage.Members)
    {
        ActorGiveBackRequest request;
        request.ActorId = cMember.ActorId;
        request.HoldId = acMessage.HoldId;
        m_transport.Send(request);
    }
    (*cHold)->Current = Hold::State::kEnded;
    m_holds.erase(cHold);
}

// Each member still held under this hold's hold goes back, its feature's message before the first: one in a newer
// hold, or back already, is left alone.
void HoldService::Return(Hold::Record& aRecord) noexcept
{
    aRecord.Returning = true;
    DiesHere(aRecord, false);
    // Locks at once; a taken member after its next update, or at once if dead (its graph's last ops are its death's).
    for (const auto& cMember : aRecord.Targets)
    {
        if (!HeldIn(cMember.SessionId, aRecord.HoldId))
            continue;
        // Its own take, not the hold's: one member gone before the grant leaves the others taken.
        const bool cTaken = cMember.Take && m_held.at(cMember.SessionId).Took;
        const uint32_t cFormId = Utils::GetFormIdBySessionId(cMember.SessionId);
        GiveBack(cMember.SessionId, !cTaken || (cFormId && m_actorBridge.IsActorDead(cFormId)), std::exchange(aRecord.Before, {}));
    }
}

void HoldService::OnHold(const NotifyHold& acMessage) noexcept
{
    m_world.GetActionHolds().Set(acMessage.ForId, {acMessage.Tick, acMessage.HoldId, MemberIds(acMessage), true, acMessage.Kind});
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
        return OnHeld(acMessage);
    OnOrphaned(acMessage);
    // A member passed on to another game's hold (a passenger driving on): a hold of ours that held it ends.
    std::erase_if(m_holds, [&](const HoldRecord& acpRecord) {
        const bool cPassed = acpRecord->HoldId && acpRecord->HoldId != acMessage.HoldId && std::ranges::any_of(acpRecord->Targets, [&](const Hold::Target& acTarget) {
            return std::ranges::find(acMessage.Members, acTarget.SessionId, &Payloads::HoldMember::ActorId) != acMessage.Members.end();
        });
        if (cPassed)
        {
            DiesHere(*acpRecord, false);
            acpRecord->Current = Hold::State::kEnded;
        }
        return cPassed;
    });
}

void HoldService::TakeMember(const Payloads::HoldMember& acMember, const NotifyHold& acHold) noexcept
{
    Held& held = m_held[acMember.ActorId];
    held.HoldId = acHold.HoldId;
    for (Pending& pending : m_giveBacks)
        if (pending.SessionId == acMember.ActorId && !pending.HoldId)
            pending.HoldId = acHold.HoldId;
    if (!acMember.Take)
        return; // locked: busy, its owner's still
    const entt::entity cEntity = EntityOf(acMember.ActorId);
    if (cEntity == entt::null)
    {
        // Gone from this game since it asked (a cell change): back at once, nobody left to simulate it here.
        spdlog::warn("Hold {} of {:X}: not on this game, given back", acHold.HoldId, acMember.ActorId);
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
        // A give-back asked before this hold came: this game's actor to read from now.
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
    spdlog::warn("Hold {} of {:X}: this game cannot take it, given back", acHold.HoldId, cFormId);
    GiveBack(acMember.ActorId, true);
    m_held.erase(acMember.ActorId);
}

void HoldService::GiveBack(uint32_t aSessionId, bool aNow, std::function<void()> aBefore) noexcept
{
    const entt::entity cEntity = EntityOf(aSessionId);
    const uint32_t cFormId = cEntity != entt::null && m_world.all_of<LocalComponent>(cEntity) ? m_world.get<FormIdComponent>(cEntity).Id : 0;
    const auto cUpdates = cFormId ? m_world.GetGraphStreams().Updates(cFormId) : std::nullopt;
    const auto cHeld = m_held.find(aSessionId);
    m_giveBacks.push_back({aSessionId, cHeld != m_held.end() ? cHeld->second.HoldId : 0, m_world.GetTick(), cFormId,
                           cUpdates ? cUpdates->Count : 0, aNow, false, std::move(aBefore)});
    if (aNow)
        RunGiveBacks();
}

void HoldService::RunGiveBacks() noexcept
{
    std::vector<Pending> due;
    std::erase_if(m_giveBacks, [&](Pending& aPending) {
        if (!aPending.HoldId)
        {
            if (m_world.GetTick() < aPending.Asked + cUnheardHoldMs)
                return false;
            spdlog::info("Give-back of {:X}: its hold never came", aPending.SessionId);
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
        request.HoldId = pending.HoldId;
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

void HoldService::OnGiveBack(const NotifyActorGiveBack& acMessage) noexcept
{
    if (acMessage.Ended)
    {
        m_world.GetActionHolds().End(acMessage.HoldId);
        std::erase_if(m_holds, [&](const HoldRecord& acpRecord) {
            if (!acpRecord->HoldId || acpRecord->HoldId != acMessage.HoldId)
                return false;
            DiesHere(*acpRecord, false);
            acpRecord->Current = Hold::State::kEnded;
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
    // Taken for the hold: a copy again. A copy here goes where the holder left it (the host's game takes it later).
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

void HoldService::OnUpdate(const UpdateEvent&) noexcept
{
    RunGiveBacks();
    for (Pending& pending : m_giveBacks)
        pending.Waited = true;
    for (size_t i = 0; i < m_holds.size(); ++i)
    {
        Hold::Record& record = *m_holds[i];
        if (record.Current != Hold::State::kHeld || record.Returning || record.Forgotten)
            continue;
        RunDeaths(record);
        if (record.Dropped && Settled(record))
            Return(record);
    }
    RunWords();
}

void HoldService::OnHoldKill(const NotifyHoldKill& acMessage) noexcept
{
    m_words.push_back({acMessage.VictimId, acMessage.KillerId});
    RunWords();
}

void HoldService::RunWords() noexcept
{
    std::erase_if(m_words, [&](Word& aWord) {
        const uint32_t cFormId = Utils::GetFormIdBySessionId(aWord.VictimId);
        const auto cOwn = cFormId ? m_actorBridge.Own(cFormId) : std::nullopt;
        if (!cOwn)
            return true;
        const bool cLive = m_world.GetActionHolds().Holds(aWord.KillerId, aWord.VictimId, Payloads::Hold::kKillMove);
        switch (ReplayState::WordKills(m_actorBridge.IsActorDead(cFormId), m_actorBridge.GetActorStateFields(cFormId).InKillMove, aWord.Waited, cLive))
        {
        case ReplayState::WordKill::kWait:
            aWord.Waited = true;
            return false;
        case ReplayState::WordKill::kNow:
            m_actorBridge.ActorDieBy(*cOwn, Utils::GetFormIdBySessionId(aWord.KillerId));
            return true;
        case ReplayState::WordKill::kNever:
            return true;
        }
        return true;
    });
}

void HoldService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_held.clear();
    m_giveBacks.clear();
    for (const auto& pRecord : m_holds)
    {
        if (pRecord->Current == Hold::State::kHeld)
            DiesHere(*pRecord, false);
        pRecord->Current = Hold::State::kEnded;
    }
    m_holds.clear();
    m_words.clear();
    m_world.GetActionHolds().Clear();
}
