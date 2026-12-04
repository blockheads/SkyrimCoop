#pragma once

#include <Structs/GameId.h>

#include <cstdint>
#include <string>

// Raised when a guest's console command should execute on the host instead of locally.
struct GuestConsoleCommandEvent
{
    uint32_t TargetActorId{0};
    GameId TargetObject{};
    std::string Line{};
};
