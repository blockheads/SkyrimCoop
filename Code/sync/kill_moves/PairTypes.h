#pragma once
#include <Values/PairedAction.h>
#include <core/ActorTypes.h>
#include <vector>

namespace Coop
{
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

// One pair on this game, from its notice until the host retires it.
struct PairRun
{
    Pair pair;
    std::optional<NativeInstance> instance;
    PairObservation before;
    PairPlayback playback{PairPlayback::Waiting};
    bool blowReported{};
    bool releasing{};
    bool awaitingNotice{};
};

// The latest selection an attacker's wind-up belongs to.
struct SwingMark
{
    uint64_t id{};
    ActorKey target;
    bool admitted{};
    bool hit{};
};

enum class PairPickStep : uint8_t
{
    Native,
    Refuse,
    Request
};
enum class FinishStep : uint8_t
{
    Ignore,
    Finish,
    Report
};

struct PairBody
{
    bool dead{};
    bool knockedDown{};
    bool ragdoll{};
    bool paired{};
    bool killMove{};
};

struct PairCamera
{
    bool sameTarget{};
    bool firstPerson{};
    bool thirdPerson{};
};

// Changes a pair made to one actor, in the order they are undone.
enum class RestoreStep : uint8_t
{
    Clip,
    Random,
    KillMove,
    Killer,
    Camera,
    Position
};
struct RestoreFacts
{
    bool prepared{}; // the pair's native start was reached
    bool seeded{};
    bool scene{};
    bool inClip{};
    bool killedBefore{};
    bool killMove{};
    bool dead{};
    bool killerAssigned{};
    bool player{};
    bool firstPersonBefore{};
    PairCamera camera;
    bool failed{};
    bool sameCell{};

    [[nodiscard]] bool Inspect(RestoreStep aStep) const;
};

enum class HoldRelease : uint8_t
{
    None,
    End,
    Drop
};
struct DeathHold
{
    bool copy{};
    bool prepared{};
    bool heldBefore{};
    bool killMove{};
    bool active{};
    uint32_t count{};
};

// A native kill about to be queued, with the pair its victim and killer are in.
struct KillQuery
{
    std::optional<Origin> origin;
    bool clipDeath{};
    bool ended{};
    bool finishing{};
    bool together{}; // both actors belong to the same world's publication
    bool guarded{};
    ActorKey victim;
    ActorKey killer;
    std::optional<NativeInstance> victimPair;
    std::optional<NativeInstance> killerPair;
};
enum class KillQueueStep : uint8_t
{
    Native,
    Refuse,
    Track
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
