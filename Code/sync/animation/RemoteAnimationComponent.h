#pragma once

#include <Values/ActionEvent.h>
#include <cstdint>
#include <list>

struct RemoteAnimationComponent
{
    std::list<ActionEvent> TimePoints;
    ActionEvent LastRanAction;
    ActionEvent LastProcessedAction;
    // The Busy(kKillMove) this copy has started here, by its tick (copy/KillMoves).
    uint64_t KillMoveTick = 0;
};
