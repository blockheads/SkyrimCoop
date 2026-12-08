#include <utility>

#pragma once

/**
 * @brief Dispatched whenever an actor talks
 */
struct DialogueEvent
{
    DialogueEvent(uint32_t aActorID, std::string aVoiceFile)
        : ActorID(aActorID)
        , VoiceFile(std::move(aVoiceFile))
    {
    }

    uint32_t ActorID;
    std::string VoiceFile;
};
