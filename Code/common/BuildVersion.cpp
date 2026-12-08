#include "BuildVersion.h"

#include <BuildInfo.h>

const char* BuildCommit() noexcept
{
    return BUILD_COMMIT;
}
