#include <Events/EventDispatcher.h>
#include <VersionDb.h>
#include <Functions/Core.h>

namespace details
{
void InternalRegisterSink(void* apEventDispatcher, void* apSink) noexcept
{
    // SkyrimVM ctor RegisterSinks
    ENGINE_FUNCTION(s_registerSink, 54425);

    s_registerSink(apEventDispatcher, apSink);
}

void InternalUnRegisterSink(void* apEventDispatcher, void* apSink) noexcept
{
    // SkyrimVM dtor UnRegisterSinks
    ENGINE_FUNCTION(s_unregisterSink, 54522);

    s_unregisterSink(apEventDispatcher, apSink);
}

void InternalPushEvent(void* apEventDispatcher, void* apEvent) noexcept
{
    // "Failed to setup moving reference because it has no parent cell or no 3D" after interlocked
    ENGINE_FUNCTION(s_pushEvent, 19364);

    s_pushEvent(apEventDispatcher, apEvent);
}
} // namespace details

EventDispatcherManager* EventDispatcherManager::Get() noexcept
{
    ENGINE_FUNCTION(s_getEventDispatcherManager, 14298);

    return s_getEventDispatcherManager.Get()();
}
