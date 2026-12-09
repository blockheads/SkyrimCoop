#include <copy/HandOver/HostTakeBacks.h>

#include <core/FormIdComponent.h>
#include <core/RemoteComponent.h>
#include <core/UpdateEvent.h>
#include <animation/GraphStream.h>
#include <animation/ReplayState.h>
#include <Messages/CharacterMessages.h>
#include <characters/CharacterService.h>
#include <core/World.h>

namespace
{
constexpr uint64_t cStalledMs = 3000; // a copy whose stream stops (its graph not updating) is taken as it is
}

HostTakeBacks::HostTakeBacks(World& aWorld, entt::dispatcher& aDispatcher, std::function<void(uint32_t)> aTaken) noexcept
    : m_world(aWorld)
    , m_taken(std::move(aTaken))
{
    Listen<NotifyHoldEnd, &HostTakeBacks::OnHoldEnd>(m_connections, aDispatcher, this);
}

void HostTakeBacks::OnHoldEnd(const NotifyHoldEnd& acMessage) noexcept
{
    // A locked member's owner kept it; a taken one comes back from where its holder left it.
    for (const HoldMember& cMember : acMessage.Members)
    {
        if (!cMember.Take)
            continue;
        const auto cLeft = std::ranges::find(acMessage.Left, cMember.ActorId, &HoldLeft::ActorId);
        const HoldLeft cWhere = cLeft != acMessage.Left.end() ? *cLeft : HoldLeft{};
        m_takeBacks.push_back({cMember.ActorId, cWhere.Tick, cWhere.Whereabouts, m_world.GetTick() + cStalledMs});
    }
}

void HostTakeBacks::Update(const UpdateEvent&) noexcept
{
    std::erase_if(m_takeBacks, [this](const TakeBack& acTakeBack) { return Take(acTakeBack); });
}

bool HostTakeBacks::Take(const TakeBack& acTakeBack) noexcept
{
    const entt::entity entity = m_world.GetActorIndex().BySession<FormIdComponent>(acTakeBack.SessionId);
    // Gone, or ours all along (the host's own ride): nothing to take.
    if (entity == entt::null || !m_world.all_of<RemoteComponent>(entity))
    {
        m_taken(acTakeBack.SessionId);
        return true;
    }
    const uint32_t cFormId = m_world.get<FormIdComponent>(entity).Id;
    const auto cDone = m_world.GetGraphStreams().StreamDoneThrough(cFormId);
    if (!ReplayState::TakesOverMount(acTakeBack.Tick, cDone.has_value(), cDone.value_or(0)) && m_world.GetTick() < acTakeBack.StalledAt)
        return false;
    const auto& characters = m_world.GetCharacterService();
    if (!characters.TakeOwnership(cFormId, acTakeBack.SessionId, entity))
    {
        // Left returning (held by nobody): HostHolds refuses what this game cannot take (Holdable).
        spdlog::error("Actor {:X}: given back, but this game cannot take it", cFormId);
        return true;
    }
    spdlog::info("Actor {:X}: taken back, its last holder's ops run through {}", cFormId, acTakeBack.Tick);
    characters.PlaceAt(cFormId, acTakeBack.Whereabouts);
    m_taken(acTakeBack.SessionId);
    return true;
}
