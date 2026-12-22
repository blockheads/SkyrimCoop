#pragma once
#include <Values/PairedAction.h>
#include <cstdint>
#include <core/ActorTypes.h>
#include <vector>

namespace Coop
{
// Why a game sends no request for a picked kill move (None: it may).
enum class PickRefusal : uint8_t
{
    None,
    NotAccepting,
    Copy,
    NotOwnPlayer,
    OtherWorld,
    OtherActors,
    AttackerNotReady,
    VictimNotReady,
    SelfTarget,
    Claimed
};
[[nodiscard]] constexpr const char* Describe(PickRefusal aRefusal) noexcept
{
    switch (aRefusal)
    {
    case PickRefusal::None:
        return "requested";
    case PickRefusal::NotAccepting:
        return "not accepting input";
    case PickRefusal::Copy:
        return "the attacker is a copy";
    case PickRefusal::NotOwnPlayer:
        return "not this game's player";
    case PickRefusal::OtherWorld:
        return "another world";
    case PickRefusal::OtherActors:
        return "the keys name other actors";
    case PickRefusal::AttackerNotReady:
        return "the attacker has no registration, model or graph";
    case PickRefusal::VictimNotReady:
        return "the victim has no registration, model or graph";
    case PickRefusal::SelfTarget:
        return "the attacker targets itself";
    case PickRefusal::Claimed:
        return "a pair already claims one of them";
    }
    return "unknown";
}

enum class InstanceId : uint64_t
{
};
enum class TaskId : uint64_t
{
};
enum class PairSource : uint8_t
{
    Selection,
    Granted,
    Replay,
    Forced
};
enum class Origin : uint8_t
{
    Contact,
    PairEnd,
    ClipKill,
    EndKill,
    Script
};
// The host may still have a queued blow after this game has restored controls.
enum class PairPlayback : uint8_t
{
    Waiting,
    Performing,
    Playing,
    Finishing,
    Restored,
    Skipped
};
enum class PairExit : uint8_t
{
    Lead,
    Partner,
    Done
};
enum class PairFinish : uint8_t
{
    Hold,
    Kill,
    Restore
};
enum class StartStep : uint8_t
{
    Wait,
    Perform,
    Refuse
};
enum class StepResult : uint8_t
{
    Ignore,
    Play,
    Finish,
    Release
};

// Serial counters for diagnosing accepted jobs and completed effects in one loaded world.
struct PairTotals
{
    uint64_t queued{};
    uint64_t cancelled{};
    uint64_t delivered{};
    uint64_t awards{};
};

struct SwingWindow
{
    Attack attack;
    bool closed{};
    uint64_t requested{};
    bool started{};
};

struct SwingState
{
    uint8_t phase{};
    bool recoil{};
    bool dead{};
    bool player{};
};

struct PairActors
{
    ActorKey attacker;
    ActorKey victim;
    bool operator==(const PairActors&) const = default;
};
struct NativeInstance
{
    InstanceId id{};
    PairActors actors;
    uint32_t action{};
    uint32_t idle{};
    bool operator==(const NativeInstance&) const = default;
};

struct PairEligibility
{
    ActorKey key;
    bool player{};
    bool copy{};
    bool dead{};
    bool processMe{};
    bool playerSummon{};
};

struct SelectedSwing
{
    Attack attack;
    PairActors actors;
    bool player{};
    bool copy{};
};

struct OrdinaryHit
{
    ActorLife attacker;
    uint64_t swing{};
};

struct PairClaim
{
    ActionId pair{};
    ActorLife attacker;
    ActorLife victim;
    bool mayKill{};
    std::optional<NativeInstance> instance;
    bool ownsGraphs{};
};

struct PairView
{
    WorldId world{};
    ActorLife local;
    bool accepting{};
    std::vector<PairClaim> claims;
};

struct PairActor
{
    ActorKey key;
    Location place;
    bool dead{};
    bool knockedDown{};
    bool ragdoll{};
    bool hasClip{};
    bool killFlag{};
    bool struck{}; // Its clip sent KillActor in this instance.
    bool clipDeath{};
    std::optional<NativeInstance> instance;
    uint64_t swing{};
    bool hit{};
    uint32_t random{};
    uint32_t controls{};
    uint32_t camera{};
    bool player{};
};

struct PairObservation
{
    std::optional<PairActor> attacker;
    std::optional<PairActor> victim;
    uint64_t tick{};
};

struct PairAction
{
    ActionId pair{};
    PairActors actors;
    uint32_t type{};
    uint32_t action{};
    uint32_t idle{};
    bool flag{};
    std::string lead;
    std::string partner;
    PairSource source{};
    std::optional<PairLayout> layout;
    InstanceId instance{};
    uint64_t swing{};
};

struct Sweep
{
    ActionId pair{};
    PairActors actors;
    Location target;
    bool clear{};
};

struct Contact
{
    NativeInstance instance;
    ActorKey listener;
    bool before{};
    bool after{};
};

struct QueuedKill
{
    TaskId task{};
    ActionId pair{};
    NativeInstance instance;
    ActorLife killer;
    ActorLife victim;
    Origin origin{};
    bool victimPlayer{};
    bool victimCopy{}; // Another game owns the victim: its own game's death is the real one.
};

// KillActor on a victim's clip: the killer Skyrim named and the pair each body is in as it arrives.
struct ClipBlow
{
    ActorKey victim;
    ActorKey killer;
    NativeInstance victimPair;
    std::optional<NativeInstance> killerPair;
    bool playing{};
};

struct KillPermission
{
    bool allowed{};
    std::optional<ActorLife> credit;
};

struct KillDelivery
{
    WorldId world{};
    TaskId task{};
    ActorLife victim;
    bool aliveBefore{};
    bool aliveAfter{};
    Location place;
    uint64_t tick{};
};

struct CancelKill
{
    WorldId world{};
    TaskId task{};
};

struct PairEnded
{
    ActionId pair{};
    NativeInstance instance;
};
} // namespace Coop
