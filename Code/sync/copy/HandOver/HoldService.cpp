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
#include <Messages/CharacterMessages.h>
#include <characters/CharacterService.h>
#include <core/TransportService.h>
#include <core/SessionIds.h>
#include <core/World.h>
#include <animation/GraphStreamService.h>
#include <animation/ReplayState.h>
#include <physics/BodyService.h>

namespace
{
constexpr uint64_t cStalledMs = 3000; // a graph that stops updating: its hold ends through its last recorded update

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
    Listen<NotifyHoldEnd, &HoldService::OnHoldEnd>(m_connections, aDispatcher, this);
    Listen<NotifyHoldKill, &HoldService::OnHoldKill>(m_connections, aDispatcher, this);
    Listen<UpdateEvent, &HoldService::OnUpdate>(m_connections, aDispatcher, this);
    Listen<DisconnectedEvent, &HoldService::OnDisconnected>(m_connections, aDispatcher, this);
}

HoldService::~HoldService() noexcept
{
    for (const auto& pRecord : m_holds)
    {
        pRecord->pHolds = nullptr;
        pRecord->Current = Hold::State::kEnded;
    }
}

entt::entity HoldService::EntityOf(uint32_t aSessionId) const noexcept
{
    return m_world.GetActorIndex().BySession<FormIdComponent>(aSessionId);
}

// ---- Asking

Hold HoldService::Borrow(uint8_t aKind, const OwnedActor& acFor, uint64_t aTick, std::vector<Hold::Target> aTargets) noexcept
{
    const auto cForId = ForId(acFor);
    if (!cForId)
        return {};
    // The same action again while its hold is still its feature's (a second swing in a running pair): the first
    // hold covers it.
    const bool cRepeat = std::ranges::any_of(m_holds, [&](const HoldRecord& acpRecord) {
        return (acpRecord->In == Hold::Phase::kKept || acpRecord->In == Hold::Phase::kUnasked) && acpRecord->Kind == aKind && acpRecord->ForId == *cForId &&
               std::ranges::equal(acpRecord->Members, aTargets, {}, &Hold::Member::SessionId, &Hold::Target::SessionId);
    });
    if (cRepeat)
        return {};
    auto pRecord = std::make_shared<Hold::Record>();
    pRecord->pHolds = this;
    pRecord->Kind = aKind;
    pRecord->ForId = *cForId;
    pRecord->Tick = aTick;
    for (const Hold::Target& cTarget : aTargets)
        pRecord->Members.push_back({cTarget});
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
    for (const auto& cMember : acRecord.Members)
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
        return cForId && acpRecord->In == Hold::Phase::kUnasked && acpRecord->Current == Hold::State::kHeld && acpRecord->Kind == aKind &&
               acpRecord->ForId == *cForId;
    });
    if (cRecord == m_holds.end())
        return {};
    (*cRecord)->In = Hold::Phase::kKept;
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

HoldService::HoldRecord HoldService::Asked(const Payloads::Hold& acHold) const noexcept
{
    const auto cRecord = std::ranges::find_if(m_holds, [&](const HoldRecord& acpRecord) {
        return acpRecord->Current == Hold::State::kPending && acpRecord->Kind == acHold.Kind && acpRecord->ForId == acHold.ForId &&
               acpRecord->Tick == acHold.Tick;
    });
    return cRecord == m_holds.end() ? nullptr : *cRecord;
}

// ---- The host's answers

void HoldService::OnRefused(const NotifyHoldRefused& acMessage) noexcept
{
    m_world.GetActionHolds().Set(acMessage.ForId, {acMessage.Tick, 0, MemberIds(acMessage), false, acMessage.Kind});
    if (const HoldRecord pRecord = Asked(acMessage))
    {
        pRecord->Current = Hold::State::kRefused;
        pRecord->Reason = acMessage.Reason;
        End(pRecord);
    }
}

void HoldService::OnHold(const NotifyHold& acMessage) noexcept
{
    m_world.GetActionHolds().Set(acMessage.ForId, {acMessage.Tick, acMessage.HoldId, MemberIds(acMessage), true, acMessage.Kind});
    const entt::entity cFor = EntityOf(acMessage.ForId);
    if (cFor != entt::null && m_world.all_of<LocalComponent>(cFor))
        OnOurs(acMessage);
    else
        OnOthers(acMessage);
}

// Asked by nobody here (a passenger handed the reins): kept for its feature to adopt.
void HoldService::OnOurs(const NotifyHold& acMessage) noexcept
{
    HoldRecord pRecord = Asked(acMessage);
    if (!pRecord)
    {
        pRecord = std::make_shared<Hold::Record>();
        pRecord->pHolds = this;
        pRecord->Kind = acMessage.Kind;
        pRecord->ForId = acMessage.ForId;
        pRecord->Tick = acMessage.Tick;
        for (const auto& cMember : acMessage.Members)
            pRecord->Members.push_back({{cMember.ActorId, cMember.Take}});
        pRecord->In = Hold::Phase::kUnasked;
        m_holds.push_back(pRecord);
    }
    Hold::Record& record = *pRecord;
    record.Current = Hold::State::kHeld;
    record.HoldId = acMessage.HoldId;
    const bool cTook = std::ranges::all_of(record.Members, [&](Hold::Member& aMember) { return Take(aMember); });
    // An older hold of ours on one of its members is over (passed on within this game).
    for (const HoldRecord& cpOlder : std::vector<HoldRecord>(m_holds))
        if (cpOlder != pRecord && cpOlder->HoldId && std::ranges::any_of(cpOlder->Members, [&](const Hold::Member& acOlder) {
                return std::ranges::find(record.Members, acOlder.SessionId, &Hold::Member::SessionId) != record.Members.end();
            }))
            End(cpOlder);
    if (!cTook)
    {
        spdlog::warn("Hold {} for {:X}: this game cannot take its members, ended", record.HoldId, record.ForId);
        return AskEnd(record);
    }
    record.Taken = std::ranges::any_of(record.Members, &Hold::Member::Take);
    if (record.In == Hold::Phase::kLetGo)
        return LetGo(record);
    DiesHere(record, true);
}

bool HoldService::Take(Hold::Member& aMember) noexcept
{
    if (!aMember.Take)
        return true; // locked: busy, its owner's still
    const entt::entity cEntity = EntityOf(aMember.SessionId);
    if (cEntity == entt::null)
        return false;
    if (!m_world.all_of<RemoteComponent>(cEntity))
    {
        // Ours already: its own (the host's own ride), or taken under an older hold of ours it passes on from.
        aMember.Took = std::ranges::any_of(m_holds, [&](const HoldRecord& acpRecord) {
            return std::ranges::any_of(acpRecord->Members, [&](const Hold::Member& acOlder) { return acOlder.SessionId == aMember.SessionId && acOlder.Took; });
        });
        return true;
    }
    // A blow its copy's clip struck before the grant counted under the copy's kill hold: it runs here now (40036).
    aMember.Took = m_world.GetCharacterService().TakeOwnership(m_world.get<FormIdComponent>(cEntity).Id, aMember.SessionId, cEntity, true);
    return aMember.Took;
}

void HoldService::OnOthers(const NotifyHold& acMessage) noexcept
{
    for (const auto& cMember : acMessage.Members)
    {
        const entt::entity cEntity = EntityOf(cMember.ActorId);
        if (!cMember.Take || cEntity == entt::null)
            continue;
        if (m_world.all_of<LocalComponent>(cEntity))
            m_world.GetCharacterService().GiveUpOwnership(cEntity, cMember.ActorId, m_world.get<FormIdComponent>(cEntity).Id);
        else if (auto* pInterpolation = m_world.try_get<InterpolationComponent>(cEntity))
            pInterpolation->RestartTick = 0; // another owner's clock from here
    }
    // Its acting actor left this game before the host's word: nothing here to simulate its members, so it ends.
    if (const HoldRecord pOrphan = Asked(acMessage))
    {
        spdlog::warn("Hold {} for {:X}: its actor left this game, ended", acMessage.HoldId, acMessage.ForId);
        pOrphan->HoldId = acMessage.HoldId;
        AskEnd(*pOrphan);
        End(pOrphan);
    }
    // A member passed on to another game's hold (a passenger driving on): a hold of ours that held it is over.
    for (const HoldRecord& cpOurs : std::vector<HoldRecord>(m_holds))
        if (cpOurs->HoldId && cpOurs->HoldId != acMessage.HoldId && std::ranges::any_of(cpOurs->Members, [&](const Hold::Member& acOurs) {
                return std::ranges::find(acMessage.Members, acOurs.SessionId, &HoldMember::ActorId) != acMessage.Members.end();
            }))
            End(cpOurs);
}

// The hold is over on every game: a member this game took is a copy again, a copy goes where its holder left it
// (the host's game takes it later: HostTakeBacks).
void HoldService::OnHoldEnd(const NotifyHoldEnd& acMessage) noexcept
{
    m_world.GetActionHolds().End(acMessage.HoldId);
    const auto cOurs = std::ranges::find(m_holds, acMessage.HoldId, [](const HoldRecord& acpRecord) { return acpRecord->HoldId; });
    const HoldRecord pOurs = acMessage.HoldId && cOurs != m_holds.end() ? *cOurs : nullptr;
    for (const HoldMember& cMember : acMessage.Members)
    {
        const entt::entity cEntity = EntityOf(cMember.ActorId);
        if (cEntity == entt::null)
            continue;
        const uint32_t cFormId = m_world.get<FormIdComponent>(cEntity).Id;
        if (m_world.all_of<LocalComponent>(cEntity))
        {
            const bool cTook = pOurs && std::ranges::any_of(pOurs->Members, [&](const Hold::Member& acMine) {
                return acMine.SessionId == cMember.ActorId && acMine.Took;
            });
            if (cTook)
                m_world.GetCharacterService().GiveUpOwnership(cEntity, cMember.ActorId, cFormId);
            continue;
        }
        if (!cMember.Take)
            continue;
        if (auto* pInterpolation = m_world.try_get<InterpolationComponent>(cEntity))
            pInterpolation->RestartTick = 0; // another owner's clock from here
        const auto cLeft = std::ranges::find(acMessage.Left, cMember.ActorId, &HoldLeft::ActorId);
        if (cLeft != acMessage.Left.end() && cLeft->Whereabouts.Where == ActorWhereabouts::State::kPlaced)
            m_world.GetCharacterService().FollowOwner(cEntity, cFormId, cLeft->Whereabouts, false);
    }
    if (pOurs)
        End(pOurs);
}

void HoldService::End(const HoldRecord& acpRecord) noexcept
{
    if (acpRecord->Current == Hold::State::kHeld)
        DiesHere(*acpRecord, false);
    if (acpRecord->Current != Hold::State::kRefused)
        acpRecord->Current = Hold::State::kEnded;
    std::erase(m_holds, acpRecord);
}

// ---- While held: deaths and falls

void HoldService::DiesHere(const Hold::Record& acRecord, bool aSet) noexcept
{
    for (const auto& cMember : acRecord.Members)
    {
        const uint32_t cFormId = Utils::GetFormIdBySessionId(cMember.SessionId);
        if (const auto cCopy = cFormId ? m_actorBridge.Copy(cFormId) : std::nullopt)
            m_actorBridge.CopyDiesByItsClip(*cCopy, aSet);
    }
}

void HoldService::RunDeaths(Hold::Record& aRecord) noexcept
{
    for (Hold::Member& member : aRecord.Members)
    {
        const uint32_t cFormId = Utils::GetFormIdBySessionId(member.SessionId);
        if (member.Killed || !cFormId || !m_actorBridge.Copy(cFormId) || !m_actorBridge.IsActorDead(cFormId))
            continue;
        member.Killed = true;
        HoldKillRequest request;
        request.VictimId = member.SessionId;
        request.KillerId = aRecord.ForId;
        m_transport.Send(request);
        m_world.ctx().at<BodyService>().TakeRagdoll(member.SessionId, m_world.GetTick());
    }
}

// ---- Letting go

// Let go: held, it ends once it can; pending, once the host's word comes.
void Hold::Drop() noexcept
{
    if (!m_pRecord)
        return;
    if (m_pRecord->In != Phase::kEnding)
        m_pRecord->In = Phase::kLetGo;
    if (m_pRecord->pHolds && m_pRecord->Current == State::kHeld && m_pRecord->In == Phase::kLetGo)
        m_pRecord->pHolds->LetGo(*m_pRecord);
    m_pRecord.reset();
}

void HoldService::LetGo(Hold::Record& aRecord) noexcept
{
    aRecord.In = Hold::Phase::kLetGo;
    aRecord.LetGoAt = m_world.GetTick();
    RunDeaths(aRecord);
    DiesHere(aRecord, false);
    for (Hold::Member& member : aRecord.Members)
        if (const auto cUpdates = member.Took ? m_world.GetGraphStreams().Updates(Utils::GetFormIdBySessionId(member.SessionId)) : std::nullopt)
            member.Since = cUpdates->Count;
    TryEnd(aRecord);
}

void HoldService::TryEnd(Hold::Record& aRecord) noexcept
{
    const bool cStalled = m_world.GetTick() >= aRecord.LetGoAt + cStalledMs;
    const bool cReady = std::ranges::all_of(aRecord.Members, [&](const Hold::Member& acMember) {
        if (acMember.Killed && !m_world.ctx().at<BodyService>().RagdollSettled(acMember.SessionId))
            return false;
        // A member it simulated goes back after its next graph update (its last ops are due with it), a dead one at once.
        const uint32_t cFormId = Utils::GetFormIdBySessionId(acMember.SessionId);
        if (!acMember.Took || !cFormId || m_actorBridge.IsActorDead(cFormId))
            return true;
        const auto cUpdates = m_world.GetGraphStreams().Updates(cFormId);
        return aRecord.Waited && (!cUpdates || cUpdates->Count > acMember.Since || cStalled);
    });
    if (cReady)
        AskEnd(aRecord);
}

void HoldService::AskEnd(Hold::Record& aRecord) noexcept
{
    aRecord.In = Hold::Phase::kEnding;
    HoldEndRequest request;
    request.HoldId = aRecord.HoldId;
    for (const Hold::Member& cMember : aRecord.Members)
    {
        const entt::entity cEntity = EntityOf(cMember.SessionId);
        if (!cMember.Take || cEntity == entt::null || !m_world.all_of<LocalComponent>(cEntity))
            continue;
        const uint32_t cFormId = m_world.get<FormIdComponent>(cEntity).Id;
        const auto cUpdates = m_world.GetGraphStreams().Updates(cFormId);
        request.Left.push_back({cMember.SessionId, m_world.GetCharacterService().ReadWhereabouts(cFormId), cUpdates ? cUpdates->LastTick : 0});
    }
    // Ending it drops its members' unsent ops: they go first, then its feature's own message.
    m_world.ctx().at<GraphStreamService>().Send();
    if (const auto cBefore = std::exchange(aRecord.Before, {}))
        cBefore();
    m_transport.Send(request);
}

void HoldService::OnUpdate(const UpdateEvent&) noexcept
{
    for (const HoldRecord& cpRecord : std::vector<HoldRecord>(m_holds))
    {
        if (cpRecord->Current != Hold::State::kHeld || cpRecord->In == Hold::Phase::kEnding)
            continue;
        if (cpRecord->In != Hold::Phase::kLetGo)
        {
            RunDeaths(*cpRecord);
            continue;
        }
        cpRecord->Waited = true;
        TryEnd(*cpRecord);
    }
    RunWords();
}

// ---- The holder's word on the victim's own game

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
    for (const HoldRecord& cpRecord : std::vector<HoldRecord>(m_holds))
        End(cpRecord);
    m_words.clear();
    m_world.GetActionHolds().Clear();
}
