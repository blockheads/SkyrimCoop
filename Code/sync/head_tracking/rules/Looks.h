#pragma once
#include <head_tracking/TrackingTypes.h>
#include <span>

namespace Coop
{
[[nodiscard]] ActorLife ChooseGlance(std::span<const GlanceCandidate> aPlayers, ActorLife aHeld);
[[nodiscard]] bool AskLookDetection(bool aCopy);
[[nodiscard]] bool LoseDefault(bool aPlayer, bool aDetected, bool aTalking, bool aGreeting, bool aPackage);
[[nodiscard]] bool ProjectGlance(const HeadObservation& aSeen);
[[nodiscard]] Gaze SelectLook(const HeadObservation& aSeen, const Gaze& aProjected);
[[nodiscard]] bool ShowLook(const ActorRecord& aSource, const CopyView& aView);
} // namespace Coop
