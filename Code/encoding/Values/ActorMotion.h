#pragma once
#include <Values/Identity.h>

namespace Coop
{
// Ordinary cells use a plugin form number. Generated exterior forms have a different
// local number on each game. Their location key has the worldspace in the upper half.
[[nodiscard]] constexpr SubjectId GeneratedCell(uint32_t aWorld, int32_t aX, int32_t aY)
{
    if (!aWorld || aWorld >= 0xff000000 || aX < INT16_MIN || aX > INT16_MAX || aY < INT16_MIN || aY > INT16_MAX)
        return {};
    return SubjectId{(uint64_t{aWorld} << 32) | (uint64_t{static_cast<uint16_t>(aX)} << 16) |
                     static_cast<uint16_t>(aY)};
}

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
