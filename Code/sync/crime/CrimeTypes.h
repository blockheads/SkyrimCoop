#pragma once
#include <Values/Justice.h>
#include <copy/CopyTypes.h>
#include <holders/HolderTypes.h>

namespace Coop
{
// A warning names the thief and one owner. A confiscation at sentencing covers all guests.
// Skyrim itself transfers the host's items in the latter case, before removing the rest for jail.
struct Confiscation
{
    ActorLife thief;
    ItemId owner{};
    HolderTarget destination;
};

// The engine applies the bounty locally. The host also knows how many positive skills
// it would clear, even when its own character has fewer remaining.
struct JailSentence
{
    int32_t bounty{};
    uint32_t losses{};
};

struct LockRoll
{
    uint32_t lock{}, opening{};
    bool caught{};
};

struct FinePaid
{
    uint32_t gold{};
    std::vector<ActorLife> fighters;
};

struct Theft
{
    ActorLife player;
    SubjectId object{};
    Quantity stack;
    std::optional<HolderTarget> container;
};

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

enum class WarningTarget : uint8_t
{
    Original,
    Thief,
    Departed
};

enum class WitnessDecision : uint8_t
{
    Native,
    Drop,
    Seen
};

struct PendingWitness
{
    WitnessDecision decision{};
    ActorLife awaiting; // 37757 must find the first state of this life before dropping the crime.
};

struct WitnessFinding
{
    uintptr_t crime{};
    uint32_t witness{};
    PendingWitness result;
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
} // namespace Coop
