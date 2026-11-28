#include <DynamicPersistence.h>

#include <VersionDb.h>

BGSDynamicPersistenceManager* BGSDynamicPersistenceManager::Get() noexcept
{
    POINTER_SKYRIMSE(BGSDynamicPersistenceManager*, s_manager, 400326);
    return *s_manager.Get();
}
