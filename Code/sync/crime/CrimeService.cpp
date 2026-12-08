#include <core/DisconnectedEvent.h>
#include <crime/ICrimeBridge.h>
#include <join/GameLoadedEvent.h>
#include <core/UpdateEvent.h>
#include <core/FormIdComponent.h>
#include <core/PlayerComponent.h>
#include <core/RemoteComponent.h>
#include <crime/CrimeService.h>
#include <crime/FinePaidEvent.h>
#include <items/ContainerTransfers.h>
#include <items/PartyItems.h>
#include <utility>
#include <ports/IActorBridge.h>
#include <ports/IFormBridge.h>
#include <ports/IPlayerBridge.h>
#include <core/FormIds.h>
#include <core/TransportService.h>
#include <core/SessionIds.h>
#include <core/World.h>
#include <core/Profile.h>

CrimeService::CrimeService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport,
                           ICrimeBridge& aBridge) noexcept
    : m_world(aWorld), m_dispatcher(aDispatcher), m_transport(aTransport), m_bridge(aBridge)
{
    Listen<NotifyCrimeState, &CrimeService::OnState>(m_connections, aDispatcher, this);
    Listen<NotifyLockCrime, &CrimeService::OnLockCrime>(m_connections, aDispatcher, this);
    Listen<NotifyCrimeConfiscation, &CrimeService::OnConfiscation>(m_connections, aDispatcher, this);
    Listen<UpdateEvent, &CrimeService::OnUpdate>(m_connections, aDispatcher, this);
    Listen<DisconnectedEvent, &CrimeService::OnDisconnected>(m_connections, aDispatcher, this);
    Listen<GameLoadedEvent, &CrimeService::OnLoaded>(m_connections, aDispatcher, this);
}

CrimeService::~CrimeService() noexcept
{
    m_bridge.SetRole(ICrimeBridge::Role::Offline);
}

bool CrimeService::Judge(uint32_t aActorSessionId, const CrimeRequest& aRequest) noexcept
{
    const bool cTheft = aRequest.Action == CrimeAction::Theft || aRequest.Action == CrimeAction::ContainerTheft;
    // The lock menu needs its answer now; anything else keeps its place behind a held theft.
    const auto& actors = m_world.GetActorBridge();
    const uint32_t cActor = Utils::GetFormIdBySessionId(aActorSessionId);
    if (aRequest.Action == CrimeAction::Lockpick || (!cTheft && m_held.empty()))
    {
        const auto cCopy = actors.Copy(cActor);
        if (!cCopy)
            spdlog::debug("Crime: not judged, {:X} is not a copy", cActor);
        const bool cCaught = cCopy && m_bridge.Judge(*cCopy, aRequest);
        EndFinedFights();
        return cCaught;
    }
    m_held.push_back({aActorSessionId, aRequest, 0.0, 0});
    if (!cTheft)
        return false;
    if (const auto cCopy = actors.Copy(cActor))
        m_bridge.AskWitnesses(*cCopy);
    else
        spdlog::debug("Crime: witnesses not asked, {:X} is not a copy", cActor);
    return false;
}

void CrimeService::JudgeHeld(double aDelta) noexcept
{
    // Asked each frame a witness's state stayed under 0.3 s old (crime.md), so all have answered by then.
    constexpr double cWitnessWait = 0.5;
    while (!m_held.empty())
    {
        auto& held = m_held.front();
        const auto cActor = Utils::GetFormIdBySessionId(held.ActorSessionId);
        const auto cCopy = m_world.GetActorBridge().Copy(cActor);
        if (cActor && !cCopy)
            spdlog::debug("Crime: held crime of {:X} not judged, it is not a copy", cActor);
        const bool cTheft = held.Request.Action == CrimeAction::Theft || held.Request.Action == CrimeAction::ContainerTheft;
        if (cCopy && cTheft && (held.Asks < 2 || held.Waited < cWitnessWait))
        {
            m_bridge.AskWitnesses(*cCopy);
            ++held.Asks;
            held.Waited += aDelta;
            return;
        }
        if (cCopy) // a guest gone meanwhile has no copy to judge
            m_bridge.Judge(*cCopy, held.Request);
        m_held.erase(m_held.begin());
        EndFinedFights();
    }
}

void CrimeService::EndFinedFights() noexcept
{
    // At once: the NPC's next pick reads the party rule's reaction (crime.md, The fine).
    if (auto fighters = m_bridge.TakeFinedFighters(); !fighters.empty())
        m_dispatcher.trigger(FinePaidEvent{std::move(fighters)});
}

void CrimeService::OnLockCrime(const NotifyLockCrime& aState) noexcept
{
    m_bridge.LockCaught(aState.Attempt);
}

std::vector<CrimeConfiscation> CrimeService::TakeConfiscations() noexcept
{
    auto due = m_bridge.TakeConfiscations();
    std::erase_if(due, [](CrimeConfiscation& aDue) {
        auto actor = Utils::GetSessionIdByFormId(aDue.Actor);
        if (!actor)
            return true;
        aDue.Actor = *actor;
        if (aDue.ToActor)
            aDue.ToActor = Utils::GetSessionIdByFormId(aDue.ToActor).value_or(0);
        return false;
    });
    return due;
}

void CrimeService::OnConfiscation(const NotifyCrimeConfiscation& aDue) noexcept
{
    if (aDue.Id && aDue.Id > m_lastConfiscation)
    {
        m_lastConfiscation = aDue.Id;
        m_confiscations.push_back({.Faction = aDue.Faction, .Owner = aDue.Owner, .To = aDue.To, .ToActor = aDue.ToActor});
        ApplyConfiscations();
    }
}

void CrimeService::ApplyConfiscations() noexcept
{
    // A given-back's owner NPC may still be spawning here (CharacterService defers spawns while loading).
    std::erase_if(m_confiscations, [this](const CrimeConfiscation& acDue) {
        CrimeConfiscation due = acDue;
        if (due.ToActor)
        {
            due.ToActor = Utils::GetFormIdBySessionId(acDue.ToActor);
            if (!due.ToActor)
                return false;
        }
        if (due.Owner)
            GiveBack(due);
        else
            m_bridge.Confiscate(due);
        return true;
    });
}

void CrimeService::GiveBack(const CrimeConfiscation& acDue) noexcept
{
    // The warning's Confiscate (16120): every stack the owner owns goes to it. The owner's copy holds the host's items,
    // so each is a put the host makes, as a container menu's store (ContainerTransfers; crime.md, The steal warning).
    const uint32_t cTo = acDue.ToActor ? acDue.ToActor : ToGame(acDue.To);
    const uint32_t cPlayer = m_world.ctx().at<IPlayerBridge&>().GetPlayerFormId();
    for (auto entry : m_world.ctx().at<IFormBridge&>().GetObjectInventory(cPlayer).Entries)
    {
        // 16120 skips a quest object's list (0x14023B327); a party mirror's put would move the host's real one.
        if (entry.Count <= 0 || entry.ExtraOwner != acDue.Owner || PartyItems::IsParty(entry))
            continue;
        // One at a time: the read merges like lists, and each put's debit takes from one list (inventory-changes.md).
        const int32_t cCount = std::exchange(entry.Count, 1);
        for (int32_t i = 0; i < cCount; ++i)
            ContainerTransfers::Propose(m_world, cPlayer, cTo, entry);
    }
}

void CrimeService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    PROFILE_ZONE("CrimeService::OnUpdate");
    const auto role = !m_transport.IsOnline()            ? ICrimeBridge::Role::Offline
                      : m_transport.IsConnectedLocally() ? ICrimeBridge::Role::Host
                                                         : ICrimeBridge::Role::Guest;
    m_bridge.SetRole(role);
    if (role == ICrimeBridge::Role::Host)
    {
        std::vector<uint32_t> copies;
        for (const auto entity : m_world.view<RemoteComponent, PlayerComponent, FormIdComponent>())
            copies.push_back(m_world.get<FormIdComponent>(entity).Id);
        m_bridge.UpdatePlayers(copies);
        EndFinedFights(); // the host's own fine
        JudgeHeld(acEvent.Delta);
    }
    for (auto& request : m_bridge.TakeActions())
    {
        request.Sequence = ++m_sequence;
        m_transport.Send(request);
    }
    if (!m_confiscations.empty())
        ApplyConfiscations();
    // Guest-native events or console commands cannot override the host's latest snapshot.
    if (role == ICrimeBridge::Role::Guest && m_hasState && m_bridge.ReadGold() != m_gold)
        m_bridge.ApplyGold(m_gold);
}

void CrimeService::OnState(const NotifyCrimeState& aState) noexcept
{
    if (m_transport.IsConnectedLocally())
        return;
    m_gold = aState.Gold;
    m_hasState = true;
    m_bridge.ApplyGold(m_gold);
    for (const auto& report : aState.Reports)
        m_bridge.ShowReport(report);
}

void CrimeService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_bridge.SetRole(ICrimeBridge::Role::Offline);
    m_sequence = 0;
    m_lastConfiscation = 0;
    m_hasState = false;
    m_gold.clear();
    m_held.clear();
    m_confiscations.clear();
}

void CrimeService::OnLoaded(const GameLoadedEvent&) noexcept
{
    // The join's fresh snapshot will follow the loaded host save.
    m_hasState = false;
    m_gold.clear();
    m_held.clear();
}
