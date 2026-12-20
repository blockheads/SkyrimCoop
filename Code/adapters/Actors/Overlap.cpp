#include <AI/AIProcess.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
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
    PlayerCapsule result{{PlaceKey(aActor), at.x, at.y, at.z}};
    if (const auto* space = aActor.parentCell->worldspace; space && !aActor.parentCell->IsInterior())
        result.worldspace = space->formID;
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
    // One of the two is always a capsule. Every other pair leaves before the shared pointer is read.
    if (!CapsuleGroup(aFirst) && !CapsuleGroup(aSecond))
        return false;
    const auto pairs = m_overlaps.load();
    return pairs && m_overlapRules.passes && m_overlapRules.passes(*pairs, aFirst, aSecond);
}

void ActorCopies::PlayerArrived(const Location& aPlace)
{
    RefreshOverlaps(kLocalArrival, &aPlace);
}

void ActorCopies::RiderLanded(const ActorKey& aRider, ActorLife aHorse, bool aLocal)
{
    if (aLocal)
        return RefreshOverlaps(0, nullptr, RiderContact{0, aHorse});
    // A new graph since mounting is fine. A new registration or life is not the same rider.
    const auto rider = ResolvePlayer(aRider);
    if (rider.Get())
        RefreshOverlaps(0, nullptr, RiderContact{aRider.registration, aHorse});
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

void ActorCopies::RefreshOverlaps(uint64_t aArriving, const Location* apTarget,
                                  const std::optional<RiderContact>& aLanding)
{
    const auto previous = m_overlaps.load();
    if (!m_chooseOverlaps || (!previous && !aArriving && !aLanding))
        return;
    const PlayerOverlaps empty;
    const auto& current = previous ? *previous : empty;
    std::vector<RiderContact> contacts;
    PlayerCapsules players;
    const auto landing = [&](uint64_t aRegistration, const Actor& aRider) {
        const bool starts = aLanding && aLanding->registration == aRegistration;
        const auto last = current.landings.find(aRegistration);
        if (!starts && last == current.landings.end())
            return;
        const auto horse = starts ? aLanding->horse : last->second;
        const auto mount = ResolveBody(horse);
        if (const auto* body = mount.Get(); body && body->parentCell && !aRider.GetRiddenMount())
            contacts.push_back({aRegistration, horse, Capsule(*body)});
    };
    if (const auto* player = PlayerCharacter::Get(); player && player->parentCell)
    {
        auto& local = players.emplace(0, Capsule(*player)).first->second;
        if (aArriving == kLocalArrival && apTarget)
            local.place = *apTarget;
        landing(0, *player);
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
            landing(entry.key.registration, *actor);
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
    auto next = m_chooseOverlaps(current, players, aArriving, contacts);
    const bool refilter = m_overlapRules.landingChanged && m_overlapRules.landingChanged(previous.get(), &next, 0);
    if (next.spots.empty() && next.landings.empty())
        ClearOverlaps();
    else if (!previous || *previous != next)
    {
        m_overlaps.store(std::make_shared<const PlayerOverlaps>(std::move(next)));
        m_sharing.store(true, std::memory_order_release);
    }
    // The player's capsule is a phantom: it keeps the bodies it overlaps until filtered again (61323).
    if (auto* player = refilter ? PlayerCharacter::Get() : nullptr)
        player->RefilterCapsule();
}
} // namespace Coop::Native
