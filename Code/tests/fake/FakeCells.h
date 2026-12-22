#pragma once
#include <core/CellPort.h>
#include <core/Lookup.h>
#include <map>

namespace Coop::Tests
{
struct FakeCells final : CellPort
{
    std::map<SubjectId, uint32_t> spaces;
    std::optional<uint32_t> others; // what this game says of every other cell
    mutable unsigned lookups{};
    std::optional<uint32_t> Space(SubjectId aCell) const override
    {
        ++lookups;
        const auto* space = Find(spaces, aCell);
        return space ? *space : others;
    }
};
} // namespace Coop::Tests
