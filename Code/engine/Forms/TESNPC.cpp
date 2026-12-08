#include <Forms/TESNPC.h>
#include <VersionDb.h>
#include <Functions/Forms.h>

TESNPC* TESNPC::BuildLeveled(TESNPC* apOriginal, TESNPC* apPick) noexcept
{
    ENGINE_FUNCTION(s_buildLeveled, 14375);
    return s_buildLeveled.Get()(apOriginal, apPick);
}
