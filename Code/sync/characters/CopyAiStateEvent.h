#pragma once

#include <actorstate/AiStatePart.h>

/**
 * @brief A copy on this game took its owner's AI state (AiStateService, from the copy's record).
 */
struct CopyAiStateEvent
{
    uint32_t SessionId{};
    AiStatePart State{};
};
