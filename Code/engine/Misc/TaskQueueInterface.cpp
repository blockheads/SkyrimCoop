#include <Misc/TaskQueueInterface.h>
#include <VersionDb.h>
#include <Functions/Misc.h>

TaskQueueInterface* TaskQueueInterface::Get() noexcept
{
    POINTER_SKYRIMSE(TaskQueueInterface*, s_singleton, 403759);
    return *s_singleton.Get();
}

void TaskQueueInterface::QueueRemoveFromWorld(NiAVObject* apObject) noexcept
{
    ENGINE_FUNCTION(s_removeFromWorld, 36924);
    s_removeFromWorld.Get()(this, apObject);
}
