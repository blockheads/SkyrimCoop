#pragma once

#include <cstdint>

// One of this game's own actors left its kill move (ActorStateService): its kill-move hold ends and a refused pair's
// plain swing runs on it.
struct ActorLeftKillMoveEvent
{
    uint32_t SessionId{};
};
