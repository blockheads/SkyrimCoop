#include "ENetInterface.h"

#include <atomic>
#include <spdlog/spdlog.h>

namespace Net
{
    namespace
    {
        // Users of enet: the first initializes it, the last shuts it down.
        std::atomic<std::size_t>& Users() noexcept
        {
            static std::atomic<std::size_t> s_users = 0;
            return s_users;
        }
    }

    void ENetInterface::Acquire()
    {
        if (Users().fetch_add(1, std::memory_order_relaxed) == 0)
        {
            const int result = enet_initialize();
            if (result != 0)
            {
                spdlog::critical("[SkyrimCoopNetworking] FATAL: enet_initialize failed with error code: {}", result);
            }
            else
            {
                spdlog::info("[SkyrimCoopNetworking] enet_initialize succeeded");
            }
        }
    }

    void ENetInterface::Release()
    {
        if (Users().fetch_sub(1, std::memory_order_relaxed) == 1)
        {
            enet_deinitialize();
            spdlog::info("[SkyrimCoopNetworking] enet_deinitialize called");
        }
    }
}
