#pragma once
#include <head_tracking/TrackingTypes.h>
#include <span>

namespace Coop
{
[[nodiscard]] ActorLife ChooseGlance(std::span<const GlanceCandidate> aPlayers, ActorLife aHeld);
[[nodiscard]] bool AskLookDetection(bool aCopy);
[[nodiscard]] bool CanSampleLooks(bool aPlaying, uint64_t aNow, uint64_t aNext);
[[nodiscard]] uint64_t NextLookSample(uint64_t aNow);
[[nodiscard]] uint64_t NextGlance(uint64_t aNow);
[[nodiscard]] bool CanLook(const HeadObservation& aSeen);
[[nodiscard]] ActorLife HeldGlance(const ProjectedLook* apLast, ActorLife aBody);
[[nodiscard]] GlanceStep DecideProjection(const HeadObservation& aSeen, const ProjectedLook* apLast, ActorLife aBody,
                                          uint64_t aNow);
[[nodiscard]] AmbientStep DecideAmbient(bool aCopy, bool aNpc);
[[nodiscard]] bool KeepAmbient(bool aPlayer);
[[nodiscard]] Gaze ShownGaze(const ActorLook* apLook, ActorLife aBody);
[[nodiscard]] bool ProjectGlance(const HeadObservation& aSeen);
[[nodiscard]] Gaze SelectLook(const HeadObservation& aSeen, const Gaze& aProjected);
[[nodiscard]] bool ShowLook(const ActorRecord& aSource, const CopyView& aView);
} // namespace Coop
