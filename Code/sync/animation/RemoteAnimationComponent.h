#pragma once

#include <Values/ActionEvent.h>
#include <list>
#include <optional>

struct RemoteAnimationComponent
{
    std::list<ActionEvent> TimePoints;
    ActionEvent LastRanAction;
    ActionEvent LastProcessedAction;
    // Last kill move pair start reached before Busy(kKillMove) arrived: played if Busy appears for its tick.
    std::optional<ActionEvent> RememberedKillMove;
};
