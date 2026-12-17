#pragma once
#include <crime/CrimeTypes.h>
#include <span>

namespace Coop
{
// A 37422 target and the item's owning base or faction. A local form is only
// meaningful during the call which looked it up. It never travels on the wire.
struct TheftTarget
{
    uint32_t form{};
    ItemId owner{};
    bool operator==(const TheftTarget&) const = default;
};

enum class Accusation : uint8_t
{
    Native,
    Ignore,
    Report, // A guest describes it to the host.
    Party
};

enum class Suspect : uint8_t
{
    Missing,
    Here,
    OtherPlayer,
    Npc
};

// 37422 also prices a container menu that has not been confirmed.
struct TheftCall
{
    bool host{}, playing{};
    Suspect thief{};
    bool menuTotal{};
    bool replaying{};
};
// Both ends of a replayed deed, read immediately before the native alarm.
struct AlarmSite
{
    bool playing{}, thief{}, target{}, sameCell{};
};
struct KeeperFacts
{
    uint32_t form{};
    bool loaded{};
    Suspect who{};
};
struct LockAttempt
{
    bool host{}, playing{};
    uint32_t opening{}, caught{};
    uint32_t lock{};
};
enum class LockStep : uint8_t
{
    Party,
    Ignore,
    Caught,
    Report
};

[[nodiscard]] Accusation DecideViolence(bool aHost, bool aPlayerAttacker, bool aPlayerVictim);
[[nodiscard]] Accusation DecideTheft(const TheftCall& aCall);
[[nodiscard]] Accusation DecideCaughtPicking(bool aHost, bool aPlaying, Suspect aVictim);
// Trespass and werewolf sightings.
[[nodiscard]] Accusation DecideSighting(bool aHost, bool aPlaying, Suspect aDoer);
[[nodiscard]] bool CanAlarm(const AlarmSite& aSite);
[[nodiscard]] uint32_t AlarmKeeper(const KeeperFacts& aKeeper);
[[nodiscard]] std::optional<TheftTarget> LooseAlarm(TheftTarget aItem, bool aCreated, bool aSameCell, uint32_t aKeeper);
[[nodiscard]] bool CountsOpening(bool aHost, bool aPlaying);
[[nodiscard]] LockStep DecideLock(const LockAttempt& aAttempt);
[[nodiscard]] bool AcceptsCaught(uint32_t aOpening, uint32_t aReply);

enum class WarningTarget : uint8_t
{
    Original,
    Thief,
    Departed
};

enum class WitnessStep : uint8_t
{
    Native,
    Wait,
    Drop,
    Seen
};

// 37764 during a replayed deed (its doer is known) or while a recorded witness reports it.
struct DetectionQuery
{
    bool replaying{}, judging{};
    bool playerTarget{};
    bool recorded{};
    bool witnessIsPlayer{};
};
struct GrudgeParties
{
    bool host{}, playing{};
    bool guestTarget{};
    bool playerWitness{};
};
struct CopyUpkeep
{
    bool copyAttack{}, reset{}, detect{};
};
enum class TrespassMark : uint8_t
{
    Clear,
    Keep,
    Warn
};

[[nodiscard]] WitnessStep StepWitness(const PendingWitness& aFinding, bool aPlaying, bool aDoerPresent, bool aDetected);
[[nodiscard]] bool AsksForDoer(bool aReplaying, bool aPlayerTarget);
[[nodiscard]] std::optional<int32_t> WitnessDetection(const DetectionQuery& aQuery);
// An NPC treats a guest's copy as the party's player once it holds something against that player.
[[nodiscard]] bool MayHoldGrudge(const GrudgeParties& aParties);
[[nodiscard]] bool HasGrudge(bool aEnemy, bool aVictim, bool aAngry, bool aKnown);
[[nodiscard]] bool ReactsToParty(int32_t aNative, bool aIgnoresCrime);
[[nodiscard]] CopyUpkeep PlanUpkeep(bool aCopyAttacked, bool aPartyAttacked, bool aChanged, bool aDetect,
                                    bool aProcess);
[[nodiscard]] TrespassMark MarkTrespass(bool aCell, bool aPartyTrespasses, bool aWarned);

struct BountyEvent
{
    bool host{}, playing{}, byPlayer{};
    bool temporary{}; // A faction made at runtime has no meaning on another game.
    BountyLine line;
};
struct GuardFacts
{
    ActorLife body;
    bool player{}, sameFaction{}, fightsPlayer{};
};
enum class SettleStep : uint8_t
{
    Leave,
    Reset,
    StopAndReset
};
struct SentencePlan
{
    bool native{}, share{};
};
struct SeizureFacts
{
    bool session{}, host{}, playing{};
    WarningTarget recipient{};
    ActorLife thief;
    bool sentencing{}; // 40659 or 40655 is emptying the local player's bag.
    bool owner{}, destination{};
};
struct SeizurePlan
{
    bool native{}, report{};
};

// The host's character holds the party's one criminal record.
[[nodiscard]] bool UsesPartyRecord(Suspect aWho);
[[nodiscard]] WarningTarget SuspectOfWarning(Suspect aWho);
[[nodiscard]] WarningTarget Warned(bool aPlayerSlot, bool aThief, bool aDeparted);
[[nodiscard]] bool AnnouncesBounty(const BountyEvent& aEvent);
[[nodiscard]] bool RunsPunishment(bool aHost, bool aPlaying, uint32_t aFaction);
// Synchronized animation can defer the entire operation to a later 40655.
[[nodiscard]] bool JailBegan(uint32_t aFaction, uint32_t aJailFaction, int32_t aSentence);
[[nodiscard]] std::vector<ActorLife> PaidFighters(std::span<const GuardFacts> aGuards);
[[nodiscard]] SettleStep SettleFighter(Suspect aWho);
[[nodiscard]] SentencePlan PlanSentence(bool aSession, bool aHost, bool aPlaying, int32_t aBounty);
[[nodiscard]] SeizurePlan PlanSeizure(const SeizureFacts& aFacts);
} // namespace Coop
