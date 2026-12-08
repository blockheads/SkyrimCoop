#include <Misc/Lock.h>
#include <VersionDb.h>
#include <Functions/Misc.h>

void Lock::SetLock(bool aIsLocked) noexcept
{
    ENGINE_FUNCTION(realSetLock, 12401);

    return realSetLock(this, aIsLocked);
}
