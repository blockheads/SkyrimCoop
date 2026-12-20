#pragma once
#include <Values/ActorMotion.h>
#include <Values/Holdings.h>
#include <Values/WorldObject.h>
#include <Wire/Archive.h>
#include <compare>
#include <optional>
#include <vector>

namespace Coop
{
// A loose reference uses its stable placed ID. An actor always names a particular life.
struct BodyId
{
    SubjectId subject{};
    LifeId life{};
    template <class T> void Fields(T& a) noexcept
    {
        a(subject, life);
    }
    auto operator<=>(const BodyId&) const = default;
};

struct BodyVector
{
    float x{}, y{}, z{};
    template <class T> void Fields(T& a) noexcept
    {
        a(x, y, z);
    }
    bool operator==(const BodyVector&) const = default;
};

struct RigidPose
{
    BodyVector position;
    BodyRotation rotation;
    BodyVector linear;
    BodyVector angular;
    template <class T> void Fields(T& a) noexcept
    {
        a(position, rotation, linear, angular);
    }
    bool operator==(const RigidPose&) const = default;
};

enum class BodyPhase : uint8_t
{
    Loose,
    Dead,
    Down,
    Rising,
    Standing
};

// The collision tree's order for a reference, the ragdoll instance's order for an actor.
// The action and tick apply to every part together.
struct BodySample
{
    BodyId id;
    ActionId action{};
    uint64_t tick{};
    BodyPhase phase{};
    Location root;
    std::vector<RigidPose> parts;
    template <class T> void Fields(T& a) noexcept
    {
        a(id, action, tick, phase, root, Wire::List(parts, 255));
    }
    bool operator==(const BodySample&) const = default;
};

enum class BodyChange : uint8_t
{
    Wake,
    Touch,
    Spread,
    Drag,
    Release,
    Rest,
    Place,
    Stand
};

struct BodyEdit
{
    BodyChange change{};
    ActorLife player;
    BodySample sample;
    BodyId source;
    ActionId sourceAction{};
    template <class T> void Fields(T& a) noexcept
    {
        a(change, player, sample, source, sourceAction);
    }
    bool operator==(const BodyEdit&) const = default;
};

struct BodyTrack
{
    BodySample latest;
    PlayerId writer{};
    bool resting{};
    ActorLife dragger;
    template <class T> void Fields(T& a) noexcept
    {
        a(latest, writer, resting, dragger);
    }
    bool operator==(const BodyTrack&) const = default;
};

// A keyframed item's part: its node's place within its parent. A clutter body writes it while dynamic (set local, 0x8).
struct PartPlace
{
    BodyVector position;
    BodyRotation rotation;
    template <class T> void Fields(T& a) noexcept
    {
        a(position, rotation);
    }
    bool operator==(const PartPlace&) const = default;
};

struct BodySetting
{
    SubjectId object{};
    uint32_t motion{}; // Zero expires a prior notification without changing native motion.
    bool activate{};
    std::optional<ObjectPose> place; // keyframed (4) only: where the host's script holds the loose item
    std::vector<PartPlace> parts;    // with place: each collision part's node, in the model's collision order
    template <class T> void Fields(T& a) noexcept
    {
        a(object, motion, activate, place, Wire::List(parts, 255));
    }
    bool operator==(const BodySetting&) const = default;
};
} // namespace Coop
