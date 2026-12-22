#pragma once
#include <Values/ActorMotion.h>
#include <optional>

namespace Coop
{
struct CellPort
{
    virtual ~CellPort() = default;
    // A cell's worldspace, zero indoors, loaded or not. Empty for a cell this game does not know.
    [[nodiscard]] virtual std::optional<uint32_t> Space(SubjectId aCell) const = 0;
};

// Either of two cells is known to be an interior, which only a door leaves.
[[nodiscard]] inline bool Indoors(const CellPort* apCells, SubjectId aFrom, SubjectId aTo)
{
    return apCells && aFrom != aTo && (apCells->Space(aFrom) == 0u || apCells->Space(aTo) == 0u);
}
} // namespace Coop
