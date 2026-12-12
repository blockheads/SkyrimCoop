#pragma once

#include <enet6/enet.h>
#include <cstdint>

namespace Net
{
    struct ENetInterface
    {
        static void Acquire();
        static void Release();
    };

    // Use pointer-based connection ID for enet6
    using ConnectionId_t = uintptr_t;
}
