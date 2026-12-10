#pragma once

#include <animation/KnockReplay.h>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>

namespace ReplayState
{
// ActorState1::sitSleepState's wants-to-stand: from an exit action until its clip's own exit event (42835).
constexpr uint8_t kSitWantsToStand = 4;

// A copy held off its stream for a pair with this game's actor stays on its own body until its half has played out:
// out of the pair's instance and its kill move, on its mount (GETTING_ON_OFF_MOUNT, to 42881) or off it (no
// Actor::Dismount sets that on a copy: its sit state).
constexpr bool CopyOwnBody(bool aInPair, bool aInKillMove, bool aGettingOnOff, uint8_t aSitState) noexcept
{
    return aInPair || aInKillMove || aGettingOnOff || aSitState == kSitWantsToStand;
}

// A copy's bodies take its owner's layer (seated, mounted: SetCopyPhysics) unless they are its own ragdoll's: lying in
// it or getting up (its knock state's: KnockReplay), a kill move's victim state's (AddRagdollHandler 42873;
// physics.md), or its death's: dead, or holding its pose for its owner's death (PoseHeld).
constexpr bool TakesOwnerBodies(bool aLiesInRagdoll, uint8_t aKnock, bool aInKillMove, bool aDying) noexcept
{
    return !aLiesInRagdoll && !KnockReplay::BodiesSimulated(aKnock) && !aInKillMove && !aDying;
}

// Playing a "pa_Kill..." action puts its actor and its target in a kill move (39004: EnterKillMove 38613 on each);
// two copies that take the pair from their streams play no action, so it is done for them at the action, both in
// one frame. A copy made later enters from its record (ActorStateService).
constexpr bool StartsWithNoCase(std::string_view acText, std::string_view acLowerPrefix) noexcept
{
    if (acText.size() < acLowerPrefix.size())
        return false;
    for (size_t i = 0; i < acLowerPrefix.size(); ++i)
        if ((acText[i] | 0x20) != acLowerPrefix[i] && acText[i] != acLowerPrefix[i])
            return false;
    return true;
}

constexpr bool EntersKillMove(std::string_view acEvent) noexcept
{
    return StartsWithNoCase(acEvent, "pa_kill");
}

// ActorState1::sitSleepState's seated (PairedStopHandler 42868 at the get-on's end).
constexpr uint8_t kSitSeated = 3;

// ActorState1::sitSleepState's getting on: from HorseEnter (39004) until its pair's end seats it (42868).
constexpr uint8_t kSitGettingOn = 2;

// A copy takes the engine's position writes (SetPosition 19790) while stepped, or seated on a mount: its
// REFRSyncController (20318) keeps its reference on the mount (player-mount.md).
constexpr bool CopyTakesEnginePlace(bool aStepped, bool aLinkedToMount, uint8_t aSitState) noexcept
{
    return aStepped || (aLinkedToMount && aSitState == kSitSeated);
}

// A copy linked to a mount, not seated yet (sit state 0 or 2): its capsule collides with nothing, as the mount
// package's kGettingOnOffMount does for an owner (player-mount.md).
constexpr bool GettingOnMount(bool aLinked, uint8_t aSitState) noexcept
{
    return aLinked && (aSitState == 0 || aSitState == kSitGettingOn);
}

// A pair starts once each supporting actor can sweep to its mark (32792), judged on this game's positions.
// A replayed pair was judged on its owner's game (docs/re/systems/kill-moves.md).
constexpr bool PairMarkClear(bool aMoved, bool aReplayed) noexcept
{
    return aMoved || aReplayed;
}

// A yielded pair: a clip behind an uninterruptible transition (pa_KillMoveI: 0xd04) ignores pairedStop until its blend
// ends, so it is sent again while that clip plays; a new kill move is left alone.
constexpr uint8_t cClashStopUpdates = 30;
constexpr uint64_t cClashGuardMs = 5000; // past the longest kill clip

constexpr bool ResendPairStop(uint8_t aStopsLeft, bool aInKillMove, bool aInClip) noexcept
{
    return aStopsLeft && !aInKillMove && aInClip;
}

// A blow from a yielded clip: its hitter's kill move yielded and it has started no attack since, whatever half it plays
// now (HitFrame and PairEnd can share a frame). Its own new swing or pair ends this.
constexpr bool CancelledBlow(bool aInClashWindow) noexcept
{
    return aInClashWindow;
}

constexpr bool StartsAttack(std::string_view acEvent) noexcept
{
    return acEvent.starts_with("attack") || acEvent.starts_with("pa_");
}

// A kill move's victim dies on any ragdoll contact (63092). Only when both halves are this game's.
constexpr bool ContactKills(bool aPairedWithCopy) noexcept
{
    return !aPairedWithCopy;
}

// A copy at its clip's KillActor does not die (deferred kill): its graph would blend to standing until its owner's death
// action, then its ragdoll would start from there. It holds that pose instead (docs/re/systems/kill-moves.md).
constexpr uint64_t cPoseHoldMs = 1500; // a death action that never comes: its owner lived

constexpr bool PoseHeld(uint64_t aNow, uint64_t aHeldUntil, bool aDead) noexcept
{
    return !aDead && aNow < aHeldUntil;
}

// A copy never dies by itself (its scripted deferred kill) but in a kill move this game holds the host's hold of: the
// kill its clip queued (42838, 38614), counted under the hold (MiddleHigh +0x2F8 above 1), goes through.
constexpr bool ClipKills(bool aHoldHeld, uint32_t aDeferredKills) noexcept
{
    return aHoldHeld && aDeferredKills > 1;
}
// One decision for a copy's due paired action: victim's half, Busy hold, local partner (32803), or copy-pair flags.
enum class PairStep : uint8_t
{
    kSkip,          // victim's half left to attacker's pair, or non-kill-move local partner is already in a kill move
    kRemember,      // kill move without Busy yet: remember until the host answers
    kHoldStream,    // local partner, copy is on stream: hold stream off until a sync point
    kWait,          // local partner, graph not ready yet: wait in queue
    kYield,         // local partner in a losing kill move: yield its pair and retry
    kStartPair,     // local partner is free: start the pair directly (32803)
    kEnterKillMove, // two copies (or mount) in a kill move: mark both in the kill move, take state flags
    kTake,          // pair not played here: take state flags
};

struct PairInput
{
    bool KillMove = false;
    bool TargetKillMove = false;
    bool BusyHeld = false;
    bool PartnerHere = false;
    bool PartnerIsCopy = false;
    bool PartnerIsMount = false;
    bool PartnerInKillMove = false;
    bool OnStream = false;
    bool GraphReady = false;
};

constexpr PairStep DecidePair(const PairInput& acIn) noexcept
{
    if (acIn.PartnerHere && acIn.TargetKillMove)
        return PairStep::kSkip;
    if (acIn.KillMove && !acIn.BusyHeld)
        return PairStep::kRemember;
    if (acIn.PartnerHere && !acIn.PartnerIsCopy && !acIn.PartnerIsMount)
    {
        if (acIn.OnStream)
            return PairStep::kHoldStream;
        if (!acIn.GraphReady)
            return PairStep::kWait;
        if (acIn.PartnerInKillMove)
            return acIn.KillMove ? PairStep::kYield : PairStep::kSkip;
        return PairStep::kStartPair;
    }
    return acIn.KillMove && acIn.PartnerHere ? PairStep::kEnterKillMove : PairStep::kTake;
}

// A copy's own action is refused (its owner's game plays it) but for: one we force, its half of the local player's
// pair, or its half of a pair this game replays between two copies (a taken NPC's: 32803 plays it through Func5 41557,
// and refused, the pair fails). Those two are taken and never sent.
constexpr bool CopyTakesAction(bool aForced, bool aPlayersPartner, bool aReplayedPairHalf) noexcept
{
    return aForced || aPlayersPartner || aReplayedPairHalf;
}
} // namespace ReplayState
