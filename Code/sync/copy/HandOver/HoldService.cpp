#include <copy/HandOver/HoldService.h>

#include <animation/ActionHolds.h>
#include <characters/CharacterService.h>
#include <core/DisconnectedEvent.h>
#include <core/FormIdComponent.h>
#include <core/LocalComponent.h>
#include <core/SessionIds.h>
#include <core/TransportService.h>
#include <core/World.h>
#include <movement/InterpolationComponent.h>

HoldService::HoldService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    Listen<NotifyHold, &HoldService::OnHold>(m_connections, aDispatcher, this);
    Listen<NotifyHoldEnd, &HoldService::OnHoldEnd>(m_connections, aDispatcher, this);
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

Hold HoldService::Ask(uint8_t aKind, const OwnedActor& acFor, uint64_t aTick, std::vector<HoldMember> aMembers) noexcept
{
    const auto cForId = Mine(acFor);
    if (!cForId)
        return {};
    // The first hold covers a repeat; asked again, the host tells the other games again.
    if (const HoldRecord pKept = Kept(aKind, *cForId, aMembers))
    {
        Send(*pKept);
        return {};
    }
    const HoldRecord pRecord = m_holds.emplace_back(std::make_shared<Hold::Record>());
    pRecord->pHolds = this;
    pRecord->Asked.Kind = aKind;
    pRecord->Asked.ForId = *cForId;
    pRecord->Asked.Tick = aTick;
    pRecord->Asked.Members = std::move(aMembers);
    Send(*pRecord);
    return Hold(pRecord);
}

std::optional<uint32_t> HoldService::Mine(const OwnedActor& acFor) const noexcept
{
    const auto cForId = Utils::GetSessionIdByFormId(acFor.FormId());
    const entt::entity cFor = cForId ? m_world.GetActorIndex().BySession<FormIdComponent>(*cForId) : entt::null;
    const bool cMine = m_transport.IsConnected() && cFor != entt::null && m_world.all_of<LocalComponent>(cFor) &&
                       m_world.get<FormIdComponent>(cFor).Id == acFor.FormId();
    return cMine ? cForId : std::nullopt;
}

HoldService::HoldRecord HoldService::Kept(uint8_t aKind, uint32_t aForId, const std::vector<HoldMember>& acMembers) const noexcept
{
    const auto cKept = std::ranges::find_if(m_holds, [&](const HoldRecord& acpRecord) {
        return acpRecord->Guards && acpRecord->Asked.Kind == aKind && acpRecord->Asked.ForId == aForId && acpRecord->Asked.Members == acMembers;
    });
    return cKept == m_holds.end() ? nullptr : *cKept;
}

void HoldService::Send(const Hold::Record& acRecord) noexcept
{
    HoldRequest request;
    static_cast<Payloads::Hold&>(request) = acRecord.Asked;
    m_transport.Send(request);
}

// The host's answer to an ask, heard by every game: a refusal changes nothing; a grant moves its taken members to its
// holder's game, and this game's own ask is held from here.
void HoldService::OnHold(const NotifyHold& acMessage) noexcept
{
    const bool cHeld = acMessage.Reason == Payloads::Hold::kNone;
    std::vector<uint32_t> members;
    for (const HoldMember& cMember : acMessage.Members)
        members.push_back(cMember.ActorId);
    m_world.GetActionHolds().Set(acMessage.ForId, {acMessage.Tick, acMessage.HoldId, std::move(members), cHeld, acMessage.Kind});
    const auto cAsked = std::ranges::find_if(m_holds, [&](const HoldRecord& acpRecord) {
        return acpRecord->Current == Hold::State::kPending && acpRecord->Asked.Kind == acMessage.Kind &&
               acpRecord->Asked.ForId == acMessage.ForId && acpRecord->Asked.Tick == acMessage.Tick;
    });
    const HoldRecord pMine = cAsked == m_holds.end() ? nullptr : *cAsked; // none: another game's
    if (!cHeld)
    {
        if (pMine)
        {
            pMine->Reason = acMessage.Reason;
            Close(*pMine, Hold::State::kRefused);
        }
        return;
    }
    const bool cTaken = Move(acMessage.Members, pMine != nullptr, true);
    if (!pMine)
        return;
    pMine->Current = Hold::State::kHeld;
    pMine->HoldId = acMessage.HoldId;
    // Let go before the answer, or a member this game cannot simulate (gone since, a player's summon).
    if (!pMine->Guards || !cTaken)
        Release(*pMine);
}

// Over on every game: by its holder's word (Release), or the host's own (its member gone, a ride it ended). Its
// taken members are the host's game's again.
void HoldService::OnHoldEnd(const NotifyHoldEnd& acMessage) noexcept
{
    m_world.GetActionHolds().End(acMessage.HoldId);
    if (!Move(acMessage.Members, m_world.IsHosting(), false))
        spdlog::error("Hold {}: over, but the host's game cannot take a member back", acMessage.HoldId);
    const auto cOurs = std::ranges::find(m_holds, acMessage.HoldId, [](const HoldRecord& acpRecord) { return acpRecord->HoldId; });
    if (acMessage.HoldId && cOurs != m_holds.end())
        Close(*HoldRecord(*cOurs), Hold::State::kEnded);
}

bool HoldService::Move(const std::vector<HoldMember>& acMembers, bool aMine, bool aForHold) noexcept
{
    bool moved = true;
    for (const HoldMember& cMember : acMembers)
    {
        if (!cMember.Take)
            continue; // locked: its owner's still
        const entt::entity cEntity = m_world.GetActorIndex().BySession<FormIdComponent>(cMember.ActorId);
        if (cEntity == entt::null)
        {
            moved &= !aMine || !aForHold; // not here: nothing to take back, but none to hold
            continue;
        }
        const uint32_t cFormId = m_world.get<FormIdComponent>(cEntity).Id;
        const bool cWasMine = m_world.all_of<LocalComponent>(cEntity);
        if (aMine)
            // A blow its copy's clip struck before the grant counted under the copy's kill hold: it runs here now (40036).
            moved &= cWasMine || m_world.GetCharacterService().TakeOwnership(cFormId, cMember.ActorId, cEntity, aForHold);
        else if (cWasMine)
            m_world.GetCharacterService().GiveUpOwnership(cEntity, cMember.ActorId, cFormId);
        else if (auto* pInterpolation = m_world.try_get<InterpolationComponent>(cEntity))
            pInterpolation->RestartTick = 0; // another owner's clock from here
    }
    return moved;
}

void HoldService::Release(Hold::Record& aRecord) noexcept
{
    HoldEndRequest request;
    request.HoldId = aRecord.HoldId;
    Close(aRecord, Hold::State::kEnded);
    if (m_transport.IsConnected())
        m_transport.Send(request);
}

void HoldService::Close(Hold::Record& aRecord, Hold::State aState) noexcept
{
    aRecord.Current = aState;
    std::erase_if(m_holds, [&](const HoldRecord& acpRecord) { return acpRecord.get() == &aRecord; });
}

void HoldService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    for (const HoldRecord& cpRecord : std::vector<HoldRecord>(m_holds))
        Close(*cpRecord, Hold::State::kEnded);
    m_world.GetActionHolds().Clear();
}

// ---- The guard

Hold::Hold(std::shared_ptr<Record> apRecord) noexcept
    : m_pRecord(std::move(apRecord))
{
    ++m_pRecord->Guards;
}

Hold::State Hold::GetState() const noexcept
{
    return m_pRecord ? m_pRecord->Current : State::kEnded;
}

uint8_t Hold::Refusal() const noexcept
{
    return m_pRecord ? m_pRecord->Reason : 0;
}

Hold Hold::Share() const noexcept
{
    return m_pRecord ? Hold(m_pRecord) : Hold();
}

void Hold::Drop() noexcept
{
    if (!m_pRecord)
        return;
    if (--m_pRecord->Guards == 0 && m_pRecord->pHolds && m_pRecord->Current == State::kHeld)
        m_pRecord->pHolds->Release(*m_pRecord);
    m_pRecord.reset();
}
