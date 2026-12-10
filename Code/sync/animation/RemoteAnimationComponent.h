#pragma once

#include <Values/ActionEvent.h>
#include <cstdint>
#include <list>

struct RemoteAnimationComponent
{
    std::list<ActionEvent> TimePoints;
    ActionEvent LastRanAction;
    ActionEvent LastProcessedAction;
    // Tick of the last Busy(kKillMove) entry this copy already started (or marked) here.
    uint64_t LastKillMoveTick = 0;
    uint64_t KillMoveEnteredTick = 0; // the Busy this copy entered its kill move for
};
