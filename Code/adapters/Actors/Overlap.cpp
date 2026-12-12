#include <AI/AIProcess.h>
#include <Forms/TESObjectCELL.h>
#include <Havok/bhkCharacterController.h>
#include <Misc/MiddleProcess.h>
#include <PlayerCharacter.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <utility>

namespace Coop::Native
{
namespace
{
// Local player is zero, registrations count up, originals use the full handle including its generation.
uint64_t Original(uint32_t aHandle)
{
    return (1ULL << 63) | aHandle;
}

// 78553 compares every Havok query. Other bodies can share the actor's group.
uint16_t CapsuleGroup(uint32_t aFilter)
{
    if ((aFilter & 0x7fu) != bhkCharacterController::kCapsuleLayer)
        return 0;
    return static_cast<uint16_t>(aFilter >> 16);
}

PlayerCapsule Capsule(const Actor& aActor)
{
    const auto& at = aActor.position;
    PlayerCapsule result{{SubjectId{aActor.parentCell->formID}, at.x, at.y, at.z}};
    // SeatRider (40358) gives the rider's bodies the horse's group. Never exempt the horse.
    if (aActor.GetRiddenMount())
        return result;
    const auto* process = aActor.currentProcess;
    if (const auto* controller = process && process->middleProcess ? process->middleProcess->charController : nullptr)
    {
        uint32_t filter{};
        controller->GetCollisionFilterInfo(filter);
        result.group = CapsuleGroup(filter);
        result.radius = controller->radius * bhkCharacterController::kHavokToGame;
    }
    return result;
}
} // namespace

bool ActorCopies::PassThrough(uint32_t aFirst, uint32_t aSecond) const
{
    if (!m_sharing.load(std::memory_order_acquire) || !m_jobs.Published())
        return false;
    const auto first = CapsuleGroup(aFirst);
    const auto second = CapsuleGroup(aSecond);
    if (!first || !second || first == second)
        return false;
    const auto pairs = m_overlaps.load();
    return pairs && pairs->Contains(first, second);
}

void ActorCopies::PlayerArrived(const Location& aPlace)
{
    RefreshOverlaps(kLocalArrival, &aPlace);
}

void ActorCopies::FollowerArriving(uint32_t aHandle, const Location& aPlace)
{
    RefreshOverlaps(Original(aHandle), &aPlace);
}

void ActorCopies::OriginalFollowers(std::map<uint32_t, uint32_t> aHandles)
{
    m_originalFollowers = std::move(aHandles);
}

void ActorCopies::TrackFollower(ActorLife aBody, bool aMember)
{
    if (aMember)
        m_followers[aBody.actor] = aBody;
    else
        m_followers.erase(aBody.actor);
}

bool ActorCopies::SharesSpot(const Entry& aEntry) const
{
    if (aEntry.kind == CopyKind::Player)
        return true;
    const auto it = m_followers.find(aEntry.key.body.actor);
    return it != m_followers.end() && it->second == aEntry.key.body;
}

void ActorCopies::ClearOverlaps()
{
    m_sharing.store(false, std::memory_order_release);
    m_overlaps.store(nullptr);
}

void ActorCopies::RefreshOverlaps(uint64_t aArriving, const Location* apTarget)
{
    const auto previous = m_overlaps.load();
    if (!m_chooseOverlaps || (!previous && !aArriving))
        return;
    PlayerCapsules players;
    if (const auto* player = PlayerCharacter::Get(); player && player->parentCell)
    {
        auto& local = players.emplace(0, Capsule(*player)).first->second;
        if (aArriving == kLocalArrival && apTarget)
            local.place = *apTarget;
    }
    for (const auto& [id, entry] : m_entries)
    {
        if (!SharesSpot(entry) || !entry.key.registration)
            continue;
        const auto ref = entry.Resolve();
        if (const auto* actor = ref.Get(); actor && actor->parentCell)
        {
            auto capsule = Capsule(*actor);
            capsule.follower = entry.kind != CopyKind::Player;
            if (entry.key.registration == aArriving && apTarget)
                capsule.place = *apTarget;
            players.emplace(entry.key.registration, capsule);
        }
    }
    for (const auto& [form, handle] : m_originalFollowers)
    {
        const Reference ref(handle, nullptr, form);
        if (const auto* actor = ref.Get(); actor && actor->parentCell)
        {
            auto capsule = Capsule(*actor);
            capsule.follower = true;
            if (Original(handle) == aArriving && apTarget)
                capsule.place = *apTarget;
            players.emplace(Original(handle), capsule);
        }
    }
    const PlayerOverlaps empty;
    auto next = m_chooseOverlaps(previous ? *previous : empty, players, aArriving);
    if (next.spots.empty())
        ClearOverlaps();
    else if (!previous || *previous != next)
    {
        m_overlaps.store(std::make_shared<const PlayerOverlaps>(std::move(next)));
        m_sharing.store(true, std::memory_order_release);
    }
}
} // namespace Coop::Native
