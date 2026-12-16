#pragma once
#include <copy/CopyTypes.h>
#include <core/ReferenceTypes.h>
#include <optional>
#include <set>
#include <span>
#include <world/VisualTypes.h>

namespace Coop
{
[[nodiscard]] bool RelayVisual(bool aHost, bool aInterpreting, bool aScript, bool aPersonal, bool aSetup = false);
[[nodiscard]] bool ValidVisual(const WorldVisual& aVisual);
[[nodiscard]] VisualTarget NameVisual(VisualAnchor aAnchor, uint32_t aHandle, ActorLife aLocal,
                                      std::span<const ActorSource> aSources, ObjectId aObject);
[[nodiscard]] std::optional<WorldVisual> DescribeVisual(const VisualCue& aCue, VisualTarget aTarget,
                                                        VisualTarget aFacing, bool aSnapshot);
[[nodiscard]] bool SameVisual(const WorldVisual& aFirst, const WorldVisual& aSecond);

enum class VisualStep : uint8_t
{
    Forget,
    Wait,
    Draw,
    Stop
};

struct VisualPlan
{
    VisualStep step{};
    float seconds{};
};

[[nodiscard]] VisualPlan DecideVisual(const Showing& aShowing, uint64_t aNow, bool aGone, bool aReady,
                                       uint64_t aModel);

[[nodiscard]] bool KeepExistingVisual(const WorldVisual& aVisual, std::span<const uint32_t> aPlaying);
[[nodiscard]] bool CaptureVisual(bool aHost, const VisualCue& aCue);

struct VisualDelivery
{
    bool erase{}, remember{}, liveOnly{};
};
struct VisualInspection
{
    Showing showing;
    VisualPlan plan;
    uint64_t model{};
};

[[nodiscard]] bool ScanWorldVisuals(bool aInitial, bool aJoining);
[[nodiscard]] std::optional<VisualCue> RetainedVisual(VisualCue aSeen, bool aInitial, const VisualCue* apKnown,
                                                      std::span<const VisualCue> aQueued);
[[nodiscard]] VisualCue AttributeVisual(VisualCue aCue, ActorLife aLocal, const VisualCue* apKnown);
[[nodiscard]] VisualDelivery DeliverVisual(const WorldVisual& aVisual, bool aJoining);
[[nodiscard]] VisualAddress ResolveVisualTarget(VisualTarget aTarget, ActorLife aLocal,
                                                const std::optional<ObjectAddress>& aHere);
[[nodiscard]] VisualInspection InspectVisual(Showing aShowing, VisualAddress aTarget, const CopyView& aView,
                                               bool aKnownObject, const std::set<uint32_t>& aAppeared, uint64_t aNow);
[[nodiscard]] std::optional<Showing> AfterDraw(Showing aShowing, bool aSuccess, uint64_t aModel, uint64_t aNow);
[[nodiscard]] std::optional<WorldVisual> StopOnExit(const Showing& aShowing, bool aReplaced);
} // namespace Coop
