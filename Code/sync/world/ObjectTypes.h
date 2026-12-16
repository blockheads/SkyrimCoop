#pragma once
#include <Values/Holdings.h>
#include <Values/WorldCommand.h>
#include <Values/WorldObject.h>
#include <core/ActorTypes.h>
#include <core/ReferenceTypes.h>
#include <optional>
#include <variant>
#include <world/VariableTypes.h>
#include <world/VisualTypes.h>

namespace Coop
{
// A placed reference, the host's own player or NPC, or a guest's copy.
using MoveMarker = std::variant<ObjectAddress, ActorSource, ActorLife>;

struct SpawnPoint
{
    DropSite site;
    bool npc{};
};

enum class ObjectScan : uint8_t
{
    Poses,
    PosesAndAccess,
    ChangesAndAccess
};

enum class PhysicalBase : uint8_t
{
    Other,
    Door,
    Activator,
    Container,
    Static,
    MovableStatic,
    Furniture,
    Tree,
    Flora,
    LeveledItem
};

enum class ObjectKind : uint8_t
{
    Other,
    Door,
    Passage,
    Chest,
    Lever,
    Activator,
    Plant,
    Hazard,
    Cell
};

struct ObjectCounts
{
    uint64_t records{};
    uint64_t pendingGrants{};
    uint64_t ignoredMoves{};
    uint64_t cellLoads{}, sleepingCellReads{};
};

struct ObjectFacts
{
    ObjectAddress address;
    uint32_t base{};
    ObjectKind kind{};
    PhysicalState state;
    bool model{};
    bool blocked{};
    bool moving{};
    uint32_t recorded{};
};

struct Activation
{
    uint32_t form{};
    uint32_t base{};
    ObjectKind kind{};
    bool locked{};
    bool open{};
    bool blocked{};
    bool moving{};
    uint8_t level{};
};

enum class PressStep : uint8_t
{
    Local,
    Predict,
    Order,
    Refuse
};

struct ObjectDirty
{
    uint32_t form{};
    uint32_t fields{};
};

enum class ObjectOrigin : uint8_t
{
    Placed,
    Explosion,
    Attached
};

struct ObjectBirth
{
    ObjectAddress address;
    ObjectOrigin origin{};
};

struct PredictedPull
{
    uint32_t form{};
};

struct LoadedCell
{
    uint32_t form{};
};

using ObjectEvent = std::variant<ObjectDirty, ObjectBirth, ObjectClip, ObjectUse, PredictedPull, TrapTouch, TrapBlow,
                                 GlobalWrite, VisualCue, LoadedCell, WorldCommand, NpcMove>;

struct PullResult
{
    bool activated{};
    std::string clip;
};

struct ObjectOrder
{
    PlayerId player{};
    ObjectUse use;
};

struct NativeEdit
{
    uint32_t fields{};
    bool snap{};
};

struct RestRecord
{
    ObjectAddress address;
    uint32_t fields{};
    uint32_t recorded{};
};

struct ObjectPlan
{
    NativeEdit apply;
    uint32_t wait{};
};
} // namespace Coop
