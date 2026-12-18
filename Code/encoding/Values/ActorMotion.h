#pragma once
#include <Values/Identity.h>
#include <cmath>
#include <cstdint>
#include <optional>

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

// An exterior grid cell's coordinates.
struct Grid
{
    int32_t x{};
    int32_t y{};
    bool operator==(const Grid&) const = default;
};

// The exterior grid a position lies in: 4096 units a cell, rounded down, when it packs into a cell key.
[[nodiscard]] inline std::optional<Grid> GridOf(float aX, float aY)
{
    const auto x = std::floor(static_cast<double>(aX) / 4096.0);
    const auto y = std::floor(static_cast<double>(aY) / 4096.0);
    if (!(x >= INT16_MIN && x <= INT16_MAX && y >= INT16_MIN && y <= INT16_MAX))
        return {};
    return Grid{static_cast<int32_t>(x), static_cast<int32_t>(y)};
}

// A cell as its game reads it.
struct CellName
{
    uint32_t form{};
    uint32_t world{};
    std::optional<Grid> grid;
};

[[nodiscard]] constexpr SubjectId NameCell(const CellName& aCell)
{
    if (aCell.form < 0xff000000)
        return SubjectId{aCell.form};
    return aCell.grid ? GeneratedCell(aCell.world, aCell.grid->x, aCell.grid->y) : SubjectId{};
}

// Where a body is, the same on every game. A worldspace's sky cell (20543) holds that game's high flyers only.
// apUnder is the cell this game has at the position's grid, if any.
[[nodiscard]] inline SubjectId NamePlace(const CellName& aCell, bool aSky, const CellName* apUnder, float aX, float aY)
{
    if (!aSky)
        return NameCell(aCell);
    if (const auto under = apUnder ? NameCell(*apUnder) : SubjectId{}; under != SubjectId{})
        return under;
    const auto grid = GridOf(aX, aY);
    return grid ? GeneratedCell(aCell.world, grid->x, grid->y) : SubjectId{};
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
