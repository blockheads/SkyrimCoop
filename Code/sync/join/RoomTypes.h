#pragma once
#include <cstdint>

namespace Coop
{
enum class RoomState : uint8_t
{
    Idle,
    Creating,
    Joining,
    Connecting,
    Hosting,
    Connected,
    Failed
};
} // namespace Coop
