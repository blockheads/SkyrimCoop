#include "Forms/TESWorldSpace.h"
#include <Forms/TESObjectCELL.h>
#include <VersionDb.h>
#include <Functions/References.h>

TESObjectCELL* TESWorldSpace::LoadCell(int32_t aXCoordinate, int32_t aYCoordinate) noexcept
{
    ENGINE_FUNCTION(s_loadCell, 20460);
    return s_loadCell(this, aXCoordinate, aYCoordinate);
}

TESObjectCELL* TESWorldSpace::FindCellAt(int32_t aXCoordinate, int32_t aYCoordinate) noexcept
{
    ENGINE_FUNCTION(s_findCell, 13641);
    return s_findCell(this, aXCoordinate, aYCoordinate);
}
