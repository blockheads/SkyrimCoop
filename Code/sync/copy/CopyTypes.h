#pragma once
#include <Values/ActorPresentation.h>
#include <array>
#include <core/ActorTypes.h>
#include <map>
#include <optional>
#include <set>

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

struct NpcObservation
{
    uint32_t form{};
    uint32_t handle{};
    std::optional<ActorReport> actor;
    bool teammate{}; // Host census only. No actor report is sent for a flag change alone.
};

struct ActorLook
{
    ActorLife body;
    Gaze gaze;
    bool operator==(const ActorLook&) const = default;
};
using Looks = std::map<SubjectId, ActorLook>;

struct Tracking
{
    std::array<std::optional<ActorLife>, 6> slots{};
    bool firstPerson{};
    float aimYaw{};
    float aimPitch{};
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

struct NativeActor
{
    ActorKey key;
    bool process{};
    Appearance looks;
    std::vector<Garment> inventory;
    Hands hands;
    ActorCondition state;
};

struct Representation
{
    ActorRecord record;
    std::optional<ActorKey> binding;
    bool ready{};
};

struct RegistrationChange
{
    ActorKey previous;
    std::optional<ActorKey> replacement;
};

struct CopyView
{
    WorldId world{};
    PlayerId here{};
    PlayerId host{};
    ActorLife local{};
    std::map<SubjectId, Representation> actors;
    std::set<std::pair<SubjectId, LifeId>> retired;
};
enum class LifeStep : uint8_t
{
    Reject,
    Retain,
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
    Inventory,
    Hands,
    State,
    Wait,
    Ready,
    Gone,
    Stale
};
} // namespace Coop
