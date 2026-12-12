#pragma once
#include <head_tracking/TrackingTypes.h>
#include <span>

namespace Coop
{
struct TrackingCallbacks
{
    static ActorLife Glance(std::span<const GlanceCandidate> aPlayers, ActorLife aHeld);
    static bool DropDefault(bool aPlayer, bool aDetected, bool aTalking, bool aGreeting, bool aPackage);
    static bool AskDetection(bool aCopy);
};
} // namespace Coop
