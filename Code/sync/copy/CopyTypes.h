#pragma once
#include <Values/ActorPresentation.h>
#include <array>
#include <bitset>
#include <core/ActorTypes.h>
#include <map>
#include <optional>
#include <set>
#include <string_view>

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

struct CopyDrop
{
    ItemId item{};
    int32_t count{};
    bool operator==(const CopyDrop&) const = default;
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

// A queued 3D load (13057) reads the actor's base before 13023 attaches it. Swapping a placed
// copy's leveled base while that job is in flight must wait for 13023/13022 before calling Reload3D.
enum class BaseReload : uint8_t
{
    None,
    Now,
    AfterLoad
};
[[nodiscard]] BaseReload DecideBaseReload(bool aHasModel, bool aQueued, bool aDisabled) noexcept;

// Actor::flags2 bit 5 (kNoBleedoutRecovery): 38632 (every frame) and 38633 (on health restore) clear
// life state 8 on a copy whose bleedout timer and threshold are 0 unless this bit is set.
enum class BleedoutAction : uint8_t
{
    Keep,
    Set,
    Clear
};
struct BleedoutHold
{
    BleedoutAction action{BleedoutAction::Keep};
    bool holding{};
    bool operator==(const BleedoutHold&) const = default;
};
// Decide whether to set or clear kNoBleedoutRecovery while holding a copy's life state 8.
// aHolding is true only when this copy set the bit; a pre-existing bit from the NPC's own record is kept.
[[nodiscard]] BleedoutHold DecideBleedoutHold(bool aHold, bool aFlagSet, bool aHolding) noexcept;

struct NpcObservation
{
    uint32_t form{};
    uint32_t handle{};
    std::optional<ActorReport> actor;
    bool teammate{}; // Host census only. No actor report is sent for a flag change alone.
    bool revived{};  // A successful resurrection can occur entirely between censuses.
    bool fighting{};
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

// An actor's action noise (+0x11C) and the seconds it lasts (+0x120), written by SetActionValue 37711.
struct ActionNoise
{
    int32_t value{};
    float timer{};
    bool operator==(const ActionNoise&) const = default;
};

struct CopyVitality
{
    bool dead{}, clipDeath{}, dying{}, lying{}, paired{}; // Skyrim reports dead even while dying.
};

enum class CopyLifeAction : uint8_t
{
    None,
    DeferKill,
    FinishDeath
};
// What a copy's frame does in place of its UpdateAI.
struct CopyUpkeep
{
    CopyLifeAction life{};
    ActionNoise noise;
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
    std::map<ItemId, int32_t> carried;
};

enum class AppearanceUpdate : uint8_t
{
    Parts,
    SwitchRace,
    SwitchRaceAndRebuild
};
[[nodiscard]] AppearanceUpdate DecideAppearance(bool aRaceChanged, bool aHasModel);
// AIProcess::Update3DModel_Impl (39395) flags for an in-place race change whose new base already has the race:
// bit 0x20 detaches Havok (19730 -> 37307) and calls Actor::Load3D (37177, which omits InitHavok for NPCs),
// bit 0x04 rebuilds the head, and bit 0x10 runs SetScale (19665) -> Func168_37306 + InitHavok (37308 -> 37551),
// matching papyrus::Actor::SetRace (54758).
[[nodiscard]] uint8_t AppearanceEquipFlags(AppearanceUpdate aUpdate) noexcept;

// A copy's stance is its owner's. Its own upkeep (37348) finds no reason to sneak and would stand it up.
[[nodiscard]] bool RefusesOwnAction(bool aCopy, uint32_t aAction);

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
    // Player copies that waited for an owner still loading in a place this game has not loaded, and the longest wait.
    uint64_t ownerAway{};
    uint64_t ownerAwayLongestMs{};
};

// A new model's first-frame clock. away: since when its owner reports from a place this game has not loaded;
// awayMs: how long the copy has waited for its owner in all.
struct FirstFrameClock
{
    uint64_t since{};
    std::optional<uint64_t> away;
    uint64_t awayMs{};
    uint64_t checked{}; // the last time Reveal looked at it
    uint64_t running{}; // the game's running time since then, what the deadline counts
};

// A copy on its way to the screen: what it still lacks, its model's age now and when last looked at.
struct FirstFrameWait
{
    std::string_view reason;
    uint64_t age{};
    uint64_t lastAge{};
    uint64_t ownerAway{}; // how long it waited for its owner to arrive from another place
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
    [[nodiscard]] bool LivingNpc(ActorLife aBody) const
    {
        const auto row = actors.find(aBody.actor);
        if (row == actors.end())
            return false;
        const auto& record = row->second.record;
        return !record.player && record.actor.body == aBody && !record.actor.state.dead;
    }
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
    Trim,
    Wait,
    Ready,
    Gone,
    Stale
};
} // namespace Coop
