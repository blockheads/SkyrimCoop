#pragma once

#include <glm/vec3.hpp>

#include <cmath>
#include <cstdint>
#include <cstdlib>

// Exterior cells, 4096 units square, and the grid of them the engine keeps loaded around the player: 5 x 5
// (uGridsToLoad), so 2 cells each way from the player's.
namespace GridCells
{
struct Cell
{
    int32_t X{};
    int32_t Y{};
};

inline Cell At(float aX, float aY) noexcept
{
    return {static_cast<int32_t>(std::floor(aX / 4096.f)), static_cast<int32_t>(std::floor(aY / 4096.f))};
}
inline Cell At(const glm::vec3& acPosition) noexcept
{
    return At(acPosition.x, acPosition.y);
}

// aCell is in the grid loaded around aCentre.
inline bool InLoadedGrid(Cell aCell, Cell aCentre) noexcept
{
    constexpr int32_t cReach = 5 / 2;
    return std::abs(aCell.X - aCentre.X) <= cReach && std::abs(aCell.Y - aCentre.Y) <= cReach;
}
} // namespace GridCells
