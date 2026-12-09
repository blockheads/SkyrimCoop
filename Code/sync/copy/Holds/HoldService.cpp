#include <copy/Holds/HoldService.h>

#include <copy/Holds/ActionHolds.h>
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
    const HoldRecord pRecord = m_holds.emplace_back(std::make_shared<Hold::Record>());
    pRecord->pHolds = this;
    pRecord->Asked.Kind = aKind;
    pRecord->Asked.ForId = *cForId;
    pRecord->Asked.Tick = aTick;
    pRecord->Asked.Members = std::move(aMembers);
    m_transport.Send(MessageFrom<HoldRequest>(pRecord->Asked));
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

// The host's answer to an ask, heard by every game: a refusal changes nothing; a grant moves its taken members to its
// holder's game, and this game's own ask is held from here.
void HoldService::OnHold(const NotifyHold& acMessage) noexcept
{
    const bool cHeld = acMessage.Reason == Payloads::Hold::kNone;
    std::vector<uint32_t> members;
    members.reserve(acMessage.Members.size());
    for (const HoldMember& cMember : acMessage.Members)
        members.push_back(cMember.ActorId);
    m_world.GetActionHolds().Set(acMessage.ForId, {acMessage.Tick, acMessage.HoldId, std::move(members), cHeld, acMessage.Kind});
    // This game's: the ask it answers, or a hold of ours told again (the live holds, sent to a game that travelled).
    const auto cOurs = std::ranges::find_if(m_holds, [&](const HoldRecord& acpRecord) {
        if (acpRecord->Current != Hold::State::kPending)
            return cHeld && acpRecord->Asked.HoldId == acMessage.HoldId;
        return acpRecord->Asked.Kind == acMessage.Kind && acpRecord->Asked.ForId == acMessage.ForId && acpRecord->Asked.Tick == acMessage.Tick;
    });
    const HoldRecord pMine = cOurs == m_holds.end() ? nullptr : *cOurs;
    if (!cHeld)
    {
        if (pMine)
        {
            pMine->Asked = acMessage;
            Close(*pMine, Hold::State::kRefused);
        }
        m_world.GetDispatcher().trigger(HoldEvent{acMessage, Hold::State::kRefused});
        return;
    }
    const bool cMoved = Move(acMessage, pMine != nullptr, true);
    const bool cNew = m_live.insert_or_assign(acMessage.HoldId, acMessage).second;
    if (pMine)
    {
        pMine->Current = Hold::State::kHeld;
        pMine->Asked = acMessage;
        // Let go before the answer, or a member this game cannot simulate (gone since, a player's summon).
        if (!pMine->Kept || !cMoved)
            Release(*pMine);
    }
    if (cNew) // told again (a game that travelled): no change
        m_world.GetDispatcher().trigger(HoldEvent{acMessage, Hold::State::kHeld});
}

// Over on every game: by its holder's word (Release), or the host's own (its member gone, a ride it ended). Its
// taken members are the host's game's again.
void HoldService::OnHoldEnd(const NotifyHoldEnd& acMessage) noexcept
{
    m_world.GetActionHolds().End(acMessage.HoldId);
    const auto cLive = m_live.extract(acMessage.HoldId);
    if (!cLive.empty() && !Move(cLive.mapped(), m_world.IsHosting(), false))
        spdlog::error("Hold {}: over, but the host's game cannot take a member back", acMessage.HoldId);
    const auto cOurs = std::ranges::find(m_holds, acMessage.HoldId, [](const HoldRecord& acpRecord) { return acpRecord->Asked.HoldId; });
    if (acMessage.HoldId && cOurs != m_holds.end())
        Close(*HoldRecord(*cOurs), Hold::State::kEnded);
    if (!cLive.empty())
        m_world.GetDispatcher().trigger(HoldEvent{cLive.mapped(), Hold::State::kEnded});
}

bool HoldService::Move(const Payloads::Hold& acHold, bool aMine, bool aForHold) noexcept
{
    bool moved = true;
    for (const HoldMember& cMember : acHold.Members)
    {
        if (!cMember.Take)
            continue;
        const uint32_t cActorId = cMember.ActorId;
        const entt::entity cEntity = m_world.GetActorIndex().BySession<FormIdComponent>(cActorId);
        if (cEntity == entt::null)
        {
            moved &= !aMine || !aForHold; // not here: nothing to take back, but none to hold
            continue;
        }
        const uint32_t cFormId = m_world.get<FormIdComponent>(cEntity).Id;
        const bool cWasMine = m_world.all_of<LocalComponent>(cEntity);
        if (aMine)
            // A blow its copy's clip struck before the grant counted under the copy's kill hold: it runs here now (40036).
            moved &= cWasMine || m_world.GetCharacterService().TakeOwnership(cFormId, cActorId, cEntity, aForHold);
        else if (cWasMine)
            m_world.GetCharacterService().GiveUpOwnership(cEntity, cActorId, cFormId);
        else if (auto* pInterpolation = m_world.try_get<InterpolationComponent>(cEntity))
            pInterpolation->RestartTick = 0; // another owner's clock from here
    }
    return moved;
}

void HoldService::Release(Hold::Record& aRecord) noexcept
{
    HoldEndRequest request;
    request.HoldId = aRecord.Asked.HoldId;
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
    m_live.clear();
    m_world.GetActionHolds().Clear();
}
