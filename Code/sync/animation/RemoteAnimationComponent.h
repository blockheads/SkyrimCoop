#pragma once

#include <Structs/ActionEvent.h>
#include <list>

struct RemoteAnimationComponent
{
    std::list<ActionEvent> TimePoints;
    ActionEvent LastRanAction;
    ActionEvent LastProcessedAction;
    // Our updates since the head action was staged for the copy's graph update (ActorExtension::Replay).
    uint8_t StagedUpdates = 0;
};
