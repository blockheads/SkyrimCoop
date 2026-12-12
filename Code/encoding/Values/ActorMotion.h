#pragma once
#include <Values/Identity.h>

namespace Coop
{
struct Location
{
    SubjectId cell{};
    float x{};
    float y{};
    float z{};
    float yaw{};
    float pitch{};
    bool grounded{true};
    bool collides{true};
    bool lying{};
    template <class T> void Fields(T& a) noexcept
    {
        a(cell, x, y, z, yaw, pitch, grounded, collides, lying);
    }
    bool operator==(const Location&) const = default;
};

struct ActorSample
{
    ActorLife body{};
    ActionId action{};
    uint64_t tick{};
    Location place;
    template <class T> void Fields(T& a) noexcept
    {
        a(body, action, tick, place);
    }
    bool operator==(const ActorSample&) const = default;
};

enum class MotionChange : uint8_t
{
    Start,
    Teleport,
    Rest
};
struct MotionEdit
{
    MotionChange change{};
    ActorSample sample;
    template <class T> void Fields(T& a) noexcept
    {
        a(change, sample);
    }
    bool operator==(const MotionEdit&) const = default;
};

struct Handoff
{
    ActorLife body{};
    ActionId action{};
    ActorLife driver{};
    template <class T> void Fields(T& a) noexcept
    {
        a(body, action, driver);
    }
    bool operator==(const Handoff&) const = default;
};

struct MotionState
{
    ActorSample latest;
    PlayerId writer{};
    bool resting{};
    ActorLife driver{};
    template <class T> void Fields(T& a) noexcept
    {
        a(latest, writer, resting, driver);
    }
    bool operator==(const MotionState&) const = default;
};
} // namespace Coop
