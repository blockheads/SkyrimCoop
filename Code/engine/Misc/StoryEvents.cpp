#include <Misc/BGSStoryEvent.h>

#include <Functions/Misc.h>

BGSStoryEventManager* BGSStoryEventManager::Get() noexcept
{
    ENGINE_FUNCTION(s_get, 22790);
    return s_get.Get()();
}
