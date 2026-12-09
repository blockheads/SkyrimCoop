#pragma once

#include <actorstate/ActorStatePart.h>
#include <animation/WeaponState.h>

#include <cmath>

#include <cstdint>
#include <optional>

// Who writes each bit of a copy's actor state (one-simulator.md, piece 2; docs/re/systems/actor-state.md).
namespace ActorStateRules
{
// flags1 (CommonLibSSE-NG ActorState1).
constexpr uint32_t kSneaking = 1u << 9;
constexpr uint32_t kSitMask = 0xFu << 14;
constexpr uint32_t kLifeMask = 0xFu << 21;
constexpr uint32_t kKnockMask = 7u << 25;
constexpr uint32_t kAttackMask = 0xFu << 28;
// flags2 (ActorState2).
constexpr uint32_t kWeaponMask = 7u << 5;
constexpr uint32_t kWantBlocking = 0x100;
constexpr uint32_t kRecoilMask = 0xC00;

// The record's part: bits only an action sets, with no handler on the copy (sneak 37951; block by actions 45/47 in
// 39004), and the life states that are no death.
constexpr uint32_t kPartBits1 = kSneaking | kLifeMask;
constexpr uint32_t kPartBits2 = kWantBlocking;

constexpr uint32_t Take(uint32_t aOwner, uint32_t aCopy, uint32_t aMask) noexcept
{
    return (aCopy & ~aMask) | (aOwner & aMask);
}

// Sit state (flags1 bits 14-17), as a graph sync point carries it.
constexpr uint8_t SitOf(uint32_t aFlags1) noexcept { return uint8_t(aFlags1 >> 14 & 0xF); }
constexpr uint32_t WithSit(uint32_t aFlags1, uint8_t aSit) noexcept { return Take(uint32_t(aSit & 0xF) << 14, aFlags1, kSitMask); }

// A copy taking its owner's flags with an action or a graph state (its stream's action, a sync point, a replayed
// action): all but its part's bits, its own ragdoll (knock) and its own weapon transition. An action's start (attack,
// sit, recoil: 39004) comes this way, and its own handlers carry it on.
constexpr uint32_t FromSnapshot1(uint32_t aOwner, uint32_t aCopy) noexcept { return Take(aOwner, aCopy, ~(kPartBits1 | kKnockMask)); }
constexpr uint32_t FromSnapshot2(uint32_t aOwner, uint32_t aCopy) noexcept { return Take(aOwner, aCopy, ~(kPartBits2 | kWeaponMask)); }

// ACTOR_LIFE_STATE: dying (1) and dead (2) are its stream's death action's; a copy in them keeps them.
constexpr uint8_t kLifeDying = 1;
constexpr uint8_t kLifeDead = 2;
constexpr uint8_t LifeOf(uint32_t aFlags1) noexcept { return aFlags1 >> 21 & 0xF; }
constexpr bool IsDeath(uint8_t aLife) noexcept { return aLife == kLifeDying || aLife == kLifeDead; }

// A copy taking its owner's part.
constexpr uint32_t FromPart1(uint32_t aOwner, uint32_t aCopy) noexcept
{
    const bool cLife = !IsDeath(LifeOf(aOwner)) && !IsDeath(LifeOf(aCopy));
    return Take(aOwner, aCopy, cLife ? kPartBits1 : kPartBits1 & ~kLifeMask);
}
constexpr uint32_t FromPart2(uint32_t aOwner, uint32_t aCopy) noexcept { return Take(aOwner, aCopy, kPartBits2); }

// The record carries its owner's sit state too: an owner forced off its mount (40352, modes 1-2) gets sit state 0 with
// no action after one carrying 4. A copy on its stream takes that 0 at the record's frame; actions and its own handlers
// carry the rest.
constexpr uint32_t kRecordBits1 = kPartBits1 | kSitMask;
// Off its stream too when it wants to stand (4) with nothing left to leave, no mount or furniture: held on its own body
// by that 4 (CopyOwnBody), it waited for an exit clip its owner's forced stop never plays (mounts.md).
constexpr uint32_t StandsWithOwner(uint32_t aOwner, uint32_t aCopy, bool aOnStream, bool aLeftAll) noexcept
{
    return SitOf(aOwner) == 0 && (aOnStream || (aLeftAll && SitOf(aCopy) == 4)) ? WithSit(aCopy, 0) : aCopy;
}
// Off its stream with a sit state its owner has left, or held or awaiting its sync point (one taken before its owner's
// 0 would write its old sit state back): the record waits for its stream.
constexpr bool WaitsToStand(uint32_t aOwner, uint32_t aCopy, bool aOnStream, bool aPointDue) noexcept
{
    return !aOnStream && SitOf(aOwner) == 0 && (SitOf(aCopy) != 0 || aPointDue);
}

// On its stream, a part applies once the copy's playback reaches the owner's frame it was read at.
constexpr bool Due(bool aOnStream, uint64_t aPlayback, uint64_t aPartTick) noexcept
{
    return !aOnStream || aPlayback >= aPartTick;
}

// A part's kill move enters the copy's (38613, with its killer).
constexpr bool EntersKillMove(bool aPartInKillMove, bool aCopyInKillMove, bool aCopyDead) noexcept
{
    return aPartInKillMove && !aCopyInKillMove && !aCopyDead;
}

// Its end is the copy's own KillMoveEnd (42871) while its pair plays. A copy still in one its owner left, with no
// pair playing (made mid-kill-move, its end before its sync point), is taken out, its killer cleared first (38614
// kills an actor with a killer).
constexpr bool LeavesKillMove(bool aPartInKillMove, bool aCopyInKillMove, bool aCopyInPair, bool aCopyDead) noexcept
{
    return !aPartInKillMove && aCopyInKillMove && !aCopyInPair && !aCopyDead;
}

// Drawn hands: an owner's are declared once settled (drawn or sheathed), as the copy's own draw handlers (42824, 42825)
// reach the same state from its stream. Not a dead or dying owner's: its hands drop with its death, which its copies
// play later.
constexpr std::optional<bool> SettledHands(WeaponState aOwner, bool aOwnerDead) noexcept
{
    if (aOwnerDead)
        return std::nullopt;
    if (aOwner == WeaponState::Drawn)
        return true;
    if (aOwner == WeaponState::Sheathed)
        return false;
    return std::nullopt;
}
// A copy not settled as its owner's is put right, every kHandsRetry (a draw 37279 refuses stays at 1 or 4). Off its
// stream not mid-animation; on it its own draw end (42824, 37169) never comes, so any unsettled state.
constexpr double kHandsRetry = 0.25;
constexpr bool HandsSettled(bool aPartHandsUp, WeaponState aCopy) noexcept
{
    return aCopy == (aPartHandsUp ? WeaponState::Drawn : WeaponState::Sheathed);
}
constexpr bool PutsHandsRight(bool aPartHandsUp, WeaponState aCopy, bool aOnStream) noexcept
{
    return aOnStream ? !HandsSettled(aPartHandsUp, aCopy) : !IsAnimating(aCopy) && ShowsHandsUp(aCopy) != aPartHandsUp;
}

// Noise (actionValue, SetActionValue 37711: a player's bump, a swing, a cast): an actor's own engine makes its owner's;
// a copy's is its owner's from the record, never its own engine's (a replayed swing or cast).
constexpr bool MakesOwnNoise(bool aCopy) noexcept
{
    return !aCopy;
}
// A copy holds its owner's noise until the owner's part clears it; its own countdown never ends it
// (UpdateAI 37347 at 0x14067A046).
constexpr float kHeldNoise = 1.0e30f;
constexpr float CopyNoiseTimer(int32_t aNoise) noexcept
{
    return aNoise > 0 ? kHeldNoise : 0.f;
}
// A copy released to its own game ends a held noise: no countdown would.
constexpr bool HoldsOwnersNoise(float aTimer) noexcept
{
    return aTimer >= kHeldNoise;
}
// The part's state alone, its tick aside: whether an owner has anything new to declare.
inline bool SameState(const ActorStatePart& acLhs, const ActorStatePart& acRhs) noexcept
{
    return acLhs.Flags1 == acRhs.Flags1 && acLhs.Flags2 == acRhs.Flags2 && acLhs.InKillMove == acRhs.InKillMove && acLhs.Killer == acRhs.Killer &&
           acLhs.HandsUp == acRhs.HandsUp && acLhs.Noise == acRhs.Noise && std::fabs(acLhs.Alpha - acRhs.Alpha) <= 1e-4f;
}
} // namespace ActorStateRules
