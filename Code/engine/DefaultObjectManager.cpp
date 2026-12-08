#include <DefaultObjectManager.h>
#include <VersionDb.h>
#include <Functions/Core.h>

DefaultObjectManager& DefaultObjectManager::Get()
{
    ENGINE_FUNCTION(GetDefaultObjectManager, 13894);

    return GetDefaultObjectManager();
}

TESForm* DefaultObjectManager::GetObject(Object aObject) noexcept
{
    ENGINE_FUNCTION(getObject, 11436);
    return getObject(aObject);
}
