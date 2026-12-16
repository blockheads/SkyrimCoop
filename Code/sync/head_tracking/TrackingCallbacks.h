#pragma once
#include <head_tracking/TrackingTypes.h>
#include <span>

namespace Coop
{
struct TrackingCallbacks
{
    static ActorLife Glance(std::span<const GlanceCandidate> aPlayers, ActorLife aHeld);
    static bool AskDetection(bool aCopy);
    static bool CanLook(const HeadObservation& aSeen);
    static AmbientStep Ambient(bool aCopy, bool aNpc);
    static bool KeepAmbient(bool aPlayer);
    static Gaze Shown(const ActorLook* apLook, ActorLife aBody);
};
} // namespace Coop
