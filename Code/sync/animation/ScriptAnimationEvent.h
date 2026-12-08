#include <utility>

#pragma once

/**
 * @brief Dispatched when an object animation has been triggered.
 */
struct ScriptAnimationEvent
{
    ScriptAnimationEvent(uint32_t aFormID, std::string aAnimation, std::string aEventName)
        : FormID(aFormID)
        , Animation(std::move(aAnimation))
        , EventName(std::move(aEventName))
    {
    }

    uint32_t FormID;
    std::string Animation;
    std::string EventName;
};
