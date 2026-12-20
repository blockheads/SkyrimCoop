#pragma once
#include <Values/Holdings.h>
#include <Values/Identity.h>
#include <array>
#include <compare>
#include <string>

namespace Coop
{
// Matching installs share placed form numbers. A created number names only one host allocation.
struct ObjectId
{
    uint32_t form{};
    ActionId birth{};
    template <class T> void Fields(T& a) noexcept
    {
        a(form, birth);
    }
    auto operator<=>(const ObjectId&) const = default;
};

struct ObjectLock
{
    bool locked{};
    uint8_t level{};
    template <class T> void Fields(T& a) noexcept
    {
        a(locked, level);
    }
    bool operator==(const ObjectLock&) const = default;
};

struct ObjectStatus
{
    bool disabled{};
    bool deleted{};
    bool destroyed{};
    template <class T> void Fields(T& a) noexcept
    {
        a(disabled, deleted, destroyed);
    }
    bool operator==(const ObjectStatus&) const = default;
};

struct ObjectPose
{
    uint32_t cell{};
    std::array<float, 3> position{};
    std::array<float, 3> rotation{};
    template <class T> void Fields(T& a) noexcept
    {
        a(cell, position, rotation);
    }
    bool operator==(const ObjectPose&) const = default;
};

// Masks are combined and inverted against the 32-bit fields carried by ObjectReport.
inline constexpr uint32_t ObjectFlags = 1;
inline constexpr uint32_t ObjectLocked = 2;
inline constexpr uint32_t ObjectOpen = 4;
inline constexpr uint32_t ObjectHarvest = 8;
inline constexpr uint32_t ObjectHealth = 16;
inline constexpr uint32_t ObjectMove = 32;
inline constexpr uint32_t ObjectScale = 64;
inline constexpr uint32_t ObjectOwner = 128;
inline constexpr uint32_t ObjectGraph = 256;
inline constexpr uint32_t ObjectCreate = 512;
inline constexpr uint32_t CellAccess = 1024;

struct PhysicalState
{
    ObjectStatus flags;
    ObjectLock lock;
    bool open{};
    bool harvested{};
    float health{-1.f};
    ObjectPose pose;
    uint16_t scale{100};
    uint32_t owner{};
    uint16_t access{};
    bool operator==(const PhysicalState&) const = default;
};

struct ObjectReport
{
    ObjectId id;
    uint32_t base{};
    ActionId used{};
    uint32_t fields{};
    PhysicalState state;
    bool snap{};
    std::string graph;
    ActionId rest{};
    uint32_t recorded{};

    template <class T> void Fields(T& a) noexcept
    {
        a(id, base, used, fields, snap);
        if (fields & ObjectFlags)
            a(state.flags);
        if (fields & ObjectLocked)
            a(state.lock);
        if (fields & ObjectOpen)
            a(state.open);
        if (fields & ObjectHarvest)
            a(state.harvested);
        if (fields & ObjectHealth)
            a(state.health);
        if (fields & ObjectMove)
            a(state.pose);
        if (fields & ObjectScale)
            a(state.scale);
        if (fields & ObjectOwner)
            a(state.owner);
        if (fields & CellAccess)
            a(state.access);
        if (fields & ObjectGraph)
            a(graph);
        if (snap)
        {
            a(rest);
            if (rest != ActionId{})
                a(recorded);
        }
    }
    bool operator==(const ObjectReport&) const = default;
};

enum class ObjectVerb : uint8_t
{
    Activate,
    Unlock,
    Lid,
    Damage,
    Harvested,
    Refused,
    Refresh
};

struct ObjectUse
{
    ActorLife player;
    ObjectId id;
    ObjectVerb verb{};
    ActionId seen{}; // Last use for a press, completed rest for a post-wait refresh.
    uint32_t base{};
    bool open{};
    uint8_t level{};
    float health{};
    uint32_t observed{};
    template <class T> void Fields(T& a) noexcept
    {
        a(player, id, verb, seen, base, open, level, health);
        if (verb == ObjectVerb::Refresh)
            a(observed);
    }
    bool operator==(const ObjectUse&) const = default;
};

struct BeastPointChange
{
    ActorLife player;
    uint32_t form{};
    float delta{};
    template <class T> void Fields(T& a) noexcept
    {
        a(player, form, delta);
    }
    bool operator==(const BeastPointChange&) const = default;
};

struct HarvestGrant
{
    ObjectId id;
    uint32_t base{};
    ActorLife player;
    ActionId action{};
    template <class T> void Fields(T& a) noexcept
    {
        a(id, base, player, action);
    }
    bool operator==(const HarvestGrant&) const = default;
};

struct ObjectClip
{
    ObjectId id;
    std::string event;
    PlayerId playedBy{};
    template <class T> void Fields(T& a) noexcept
    {
        a(id, event, playedBy);
    }
    bool operator==(const ObjectClip&) const = default;
};

struct TrapTouch
{
    ObjectId trap;
    ActorLife target;
    enum Kind : uint8_t
    {
        Start,
        Stop,
        Hit
    };
    Kind kind{};
    std::array<float, 3> velocity{};
    std::array<float, 3> position{};
    uint32_t material{};
    uint32_t motion{};
    bool initial{};
    template <class T> void Fields(T& a) noexcept
    {
        a(trap, target, kind, velocity, position, material, motion, initial);
    }
    bool operator==(const TrapTouch&) const = default;
};

// A world script's explosion (PlaceAtMe 56203 -> 13723's EXPL branch): no reference, so only its base and place travel.
struct ScriptBlast
{
    uint32_t base{};
    DropSite site;
    template <class T> void Fields(T& a) noexcept
    {
        a(base, site);
    }
    bool operator==(const ScriptBlast&) const = default;
};

struct TrapBlow
{
    ObjectId trap;
    ActorLife target;
    float damage{};
    float push{};
    float stagger{};
    std::array<float, 3> velocity{};
    std::array<float, 3> position{};
    uint32_t material{};
    template <class T> void Fields(T& a) noexcept
    {
        a(trap, target, damage, push, stagger, velocity, position, material);
    }
    bool operator==(const TrapBlow&) const = default;
};
} // namespace Coop
