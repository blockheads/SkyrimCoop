#pragma once
#include <copy/CopyTypes.h>
#include <physics/BodyTypes.h>
#include <span>

namespace Coop
{
// Inspect is read-only on the serial thread. Scene, settings and presentation run
// together between frames. Commands apply to the exact models read in this pass.
class BodyPort
{
  public:
    virtual ~BodyPort() = default;
    [[nodiscard]] virtual std::optional<BodyRead> Inspect(SubjectId aObject) const = 0;
    // An authored exterior cell's worldspace. Zero for interiors and unknown cells.
    [[nodiscard]] virtual uint32_t Exterior(SubjectId aCell) const = 0;
    // aSleeping lists settled corpses in ID order between full polls.
    [[nodiscard]] virtual BodyScene Read(const CopyView& aView, std::span<const ActorSource> aSources,
                                         std::span<const BodyId> aWatch, std::span<const BodyId> aSleeping) = 0;
    virtual void Present(std::span<const BodyCommand> aCommands) = 0;
    [[nodiscard]] virtual uint64_t ModelOf(SubjectId aId) const = 0;
    [[nodiscard]] virtual bool SetMotion(const BodySetting& aSetting) = 0;
    // A loaded loose item whose body is keyframed: its reference's place and its parts' nodes, which the bodies
    // follow (78378).
    [[nodiscard]] virtual std::optional<KeyframedPose> KeyframedPlace(SubjectId aObject) const = 0;
    virtual bool PlaceKeyframed(SubjectId aObject, const KeyframedPose& aPose) = 0;
    virtual void Clear(bool aReplaced) = 0;
};
} // namespace Coop
