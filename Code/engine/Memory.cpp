
#include <Memory.h>
#include <VersionDb.h>
#include <Functions/Core.h>

#pragma optimize("", off)

struct GameHeap
{
    static GameHeap* Get()
    {
        POINTER_SKYRIMSE(GameHeap, s_gameHeap, 400188);

        return s_gameHeap.Get();
    }
};

// The engine's own allocate and free: our allocator hooks above run inside when installed.
void* Memory::Allocate(const size_t aSize) noexcept
{
    ENGINE_FUNCTION(s_allocate, 68115);
    return s_allocate(GameHeap::Get(), aSize, 0, false);
}

void Memory::Free(void* apData) noexcept
{
    ENGINE_FUNCTION(s_free, 68117);
    s_free(GameHeap::Get(), apData, false);
}

#pragma optimize("", on)
