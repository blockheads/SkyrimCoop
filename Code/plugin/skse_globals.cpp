// What the original immersive launcher provided: SKSE loads the plugin with no launcher or its executable highrip
// section, so the DLL defines it.
#include "SkseRipAllocator.h"

#include <windows.h>
#include <cstdlib>

void* RipAllocateN(size_t aBlockLength)
{
    auto* memory = CoopSkse::AllocateJit(aBlockLength);
    if (!memory)
    {
        OutputDebugStringA("SkyrimCoop: unable to reserve nearby executable hook memory");
        std::abort();
    }
    return memory;
}

