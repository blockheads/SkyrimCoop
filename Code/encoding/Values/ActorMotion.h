#pragma once
#include <Values/Identity.h>

namespace Coop
{
// Ordinary cells use a plugin form number. Generated exterior forms have a different
// local number on each game. Their location key has the worldspace in the upper half.
// The lowest grid is never a cell: it names the worldspace's sky cell (SkyCell).
[[nodiscard]] constexpr SubjectId GeneratedCell(uint32_t aWorld, int32_t aX, int32_t aY)
{
    if (!aWorld || aWorld >= 0xff000000 || aX <= INT16_MIN || aX > INT16_MAX || aY <= INT16_MIN || aY > INT16_MAX)
        return {};
    return SubjectId{(uint64_t{aWorld} << 32) | (uint64_t{static_cast<uint16_t>(aX)} << 16) |
                     static_cast<uint16_t>(aY)};
}

// A worldspace's sky cell (20543) holds its high flyers. Each game makes its own, with no grid.
[[nodiscard]] constexpr SubjectId SkyCell(uint32_t aWorld)
{
    if (!aWorld || aWorld >= 0xff000000)
        return {};
    return SubjectId{(uint64_t{aWorld} << 32) | 0x80008000u};
}

[[nodiscard]] constexpr bool IsSkyCell(SubjectId aCell)
{
    const auto value = static_cast<uint64_t>(aCell);
    return value >> 32 && value >> 32 < 0xff000000 && static_cast<uint32_t>(value) == 0x80008000u;
}

// A cell as its game reads it.
struct CellName
{
    uint32_t form{};
    uint32_t world{};
    bool grid{};
    int32_t x{};
    int32_t y{};
    bool sky{};
};

[[nodiscard]] constexpr SubjectId NameCell(const CellName& aCell)
{
    if (aCell.sky)
        return SkyCell(aCell.world);
    if (aCell.form < 0xff000000)
        return SubjectId{aCell.form};
    return aCell.grid ? GeneratedCell(aCell.world, aCell.x, aCell.y) : SubjectId{};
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
