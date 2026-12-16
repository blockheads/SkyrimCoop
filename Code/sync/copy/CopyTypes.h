#pragma once
#include <Values/ActorPresentation.h>
#include <array>
#include <bitset>
#include <core/ActorTypes.h>
#include <map>
#include <optional>
#include <set>
#include <span>

namespace Coop
{
struct ActorRole
{
    ActorLife body{};
    PlayerId owner{};
    bool player{};
    bool alive{true};
};

enum class ActorMode : uint8_t
{
    Local,
    Hidden,
    Copy
};

// An interrupted load must wait for the next settled world before resolving anything.
enum class CopyCleanup : uint8_t
{
    Leave,
    RetireSurvivors,
    AfterLoad
};

enum class CopyKind : uint8_t
{
    Player,
    Placed,
    Created
};

// ExtraTextDisplayData::ClearCachedName (12769) discards the only copy of a custom name.
struct NameCache
{
    bool message{}, quest{};
    int32_t instance{};
    [[nodiscard]] bool Keep(bool aWrittenByCopy) const;
};

struct SceneQuery
{
    bool guest{}, player{};
    [[nodiscard]] bool FromReport() const;
};

struct NpcObservation
{
    uint32_t form{};
    uint32_t handle{};
    std::optional<ActorReport> actor;
    bool teammate{}; // Host census only. No actor report is sent for a flag change alone.
    bool revived{};  // A successful resurrection can occur entirely between censuses.
    bool fighting{};
    // Neither a disabled actor nor a copy is one of the host's residents.
    bool disabled{}, copy{};
};

struct ActorLook
{
    ActorLife body;
    Gaze gaze;
    bool operator==(const ActorLook&) const = default;
};
using Looks = std::map<SubjectId, ActorLook>;

using AttributeMask = std::bitset<kAttributeCount>;
struct ValueChanges
{
    std::map<uint32_t, AttributeMask> local; // Read these forms on their owner.
    std::map<SubjectId, AttributeMask> copies; // Reconcile only. Never send a copy's values.
};

enum class Vital : uint8_t
{
    Health = 24,
    Magicka,
    Stamina
};
enum class PoolPart : uint8_t
{
    Permanent,
    Temporary,
    Current
};
struct PoolWrite
{
    Vital pool;
    PoolPart part;
    float value;
    bool operator==(const PoolWrite&) const = default;
};

struct CopyVitality
{
    bool dead{}, clipDeath{}, dying{}, lying{}, paired{}; // Skyrim reports dead even while dying.
};

enum class CopyLifeAction : uint8_t
{
    None,
    DeferKill,
    FinishQuietDeath // Only the owner's game raises the murder alarm.
};

struct FurnitureReading
{
    uintptr_t model{}, controller{};
    bool dead{}, knocked{}, mounted{}, paired{};
};

enum class FurnitureWork : uint8_t
{
    Sit,
    Stand,
    Unlink,
    Fall
};

// 40063 detaches graph physics before the actor's keyframed bodies become pickable.
enum class FurnitureStep : uint8_t
{
    Detach,
    Remove,
    Keyframe,
    Layer,
    Add,
    Attach
};
struct FurnitureBodies
{
    uint8_t layer{};
    bool graphsStep{true}, dynamic{}, inWorld{}, ownGroup{true};
    [[nodiscard]] std::vector<FurnitureStep> Steps(BipedState aTarget) const;
};

struct NativeActor
{
    ActorKey key;
    bool process{};
    Appearance looks;
    std::vector<Garment> inventory;
    Hands hands;
    ActorCondition state;
    bool awaitingDeath{};
    bool weaponChanging{};
    uint32_t npcBase{}; // The actual local base. looks.base is the portable face.
    bool loading{};
    bool faceMaterial{true};
};

struct NpcChoice
{
    uint32_t pick{}; // Rebuild from this template. Never attach the template itself.
    std::string name;
};

struct Representation
{
    ActorRecord record;
    std::optional<ActorKey> binding;
    bool ready{};
    uint64_t installed{}; // The first usable model completes any revival for this registration.
    bool askedPackage{}; // One failed write can solicit one fresh publication.
    uint64_t skillRevision{}; // A native skill change can invalidate training on this copy.
};

struct RegistrationChange
{
    ActorKey previous;
    std::optional<ActorKey> replacement;
};

struct CopyWaits
{
    uint64_t count{};
    uint64_t oldestMs{};
    uint64_t timeouts{};
    uint64_t drawCorrections{};
};

struct CopyView
{
    WorldId world{};
    PlayerId here{};
    PlayerId host{};
    ActorLife local{};
    std::map<SubjectId, Representation> actors;
    std::set<std::pair<SubjectId, LifeId>> retired;
    uint64_t packageChanges{}, packageOnly{};

    // A corpse can retain the same actor life and handle.
    [[nodiscard]] bool LivingNpc(ActorLife aBody) const;
};
enum class LifeStep : uint8_t
{
    Reject,
    Retain,
    Die,
    Replace
};

enum class Activity : uint8_t
{
    Ai,
    Damage,
    Script,
    Award,
    Render
};
enum class BuildStep : uint8_t
{
    Create,
    Retire,
    Appearance,
    Paint,
    Revive,
    Inventory,
    Hands,
    State,
    Wait,
    Ready,
    Gone,
    Stale
};

// The choices an adapter needs while it holds the actor. rules/Bodies.cpp makes them.
[[nodiscard]] bool ShowsOnStealthMeter(CopyKind aKind);
[[nodiscard]] bool CanReportPlayer(bool aInWorld, bool aCreating);
[[nodiscard]] bool CanReportLooks(const Appearance& aLooks);

struct RevivalSeen
{
    bool player{};
    bool wasDead{}, dead{};
    ActorMode mode{};
};
[[nodiscard]] bool StartsNewLife(const RevivalSeen& aSeen);

// An NPC the host stops reporting. A vanished actor has neither state nor place.
struct LeavingActor
{
    bool disabled{};
    bool questRole{};
    std::optional<Location> place;
};
[[nodiscard]] NpcDeparture DepartureOf(const LeavingActor& aSeen);

struct DepartedCopy
{
    bool temporary{}, player{}, disabled{}, persistent{}, loading{};
};
enum class LeaveStep : uint8_t
{
    Stay,
    Disable,
    Move
};
[[nodiscard]] LeaveStep DecideLeave(const DepartedCopy& aCopy, const NpcDeparture& aDeparture);
[[nodiscard]] bool AwayFrom(bool aSameCell, const Location& aHere, const Location& aPlace);

struct RetirePlan
{
    bool release{}; // Undo what this copy changed on the body.
    bool remove{};
    bool defer{};
};
[[nodiscard]] RetirePlan DecideRetirement(CopyKind aKind, CopyCleanup aCleanup);

struct Posture
{
    bool sneaking{};
    std::optional<uint8_t> life; // Absent while Skyrim is changing it here.
};
[[nodiscard]] std::optional<Posture> RestorePosture(uint8_t aLife, const ActorCondition& aState);

struct ValueSeen
{
    uint32_t value{};
    bool copy{};
    bool writing{}; // This game's own correction.
    ActorMode mode{};
};
enum class ValueUse : uint8_t
{
    Ignore,
    Rebuild,
    Reconcile,
    Report
};
[[nodiscard]] ValueUse DecideValueUse(const ValueSeen& aSeen, const AttributeMask& aShared);

struct OutfitChange
{
    std::vector<ItemId> off, on;
};
[[nodiscard]] OutfitChange DecideOutfit(std::span<const Garment> aWorn, std::span<const Garment> aWanted);

enum class GripStart : uint8_t
{
    Wait,
    SelectVoice,
    SelectVoiceThenRead
};
[[nodiscard]] GripStart PrepareHands(bool aItemMenu, const Hands& aWanted);
struct HandsSeen
{
    bool twoHander{}; // The wanted right item fills both hands.
    Hands held;
};
enum class GripStep : uint8_t
{
    Keep,
    Both,
    Each
};
[[nodiscard]] GripStep DecideGrip(const HandsSeen& aSeen, const Hands& aWanted);
enum class Hand : uint8_t
{
    Left,
    Right
};
[[nodiscard]] std::array<Hand, 2> HandOrder(bool aTwoHander);
struct HandWrite
{
    ItemId oldItem{}, newItem{};
    uint32_t oldSpell{}, newSpell{};
    int count{};
};
[[nodiscard]] std::optional<HandWrite> DecideHandWrite(Hand aHand, const Hands& aHeld, const Hands& aWanted);
} // namespace Coop
