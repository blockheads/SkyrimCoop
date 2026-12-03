#pragma once

#include "Message.h"

#include <Structs/GameId.h>

#include <cstdint>
#include <string>

// A guest's world-mutating console command forwarded to the host (HostObjects).
struct ConsoleCommandRequest final : MessageOf<ConsoleCommandRequest, kConsoleCommandRequest>
{
    static constexpr size_t kMaxLine = 512;

    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(TargetActorId, TargetObject, Line); }
    bool operator==(const ConsoleCommandRequest&) const noexcept = default;

    uint32_t TargetActorId{0};
    GameId TargetObject{};
    std::string Line{};
};
