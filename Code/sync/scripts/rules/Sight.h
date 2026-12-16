#pragma once
#include <copy/CopyTypes.h>
#include <party/ActivityTypes.h>
#include <scripts/SpatialTypes.h>

namespace Coop
{
[[nodiscard]] bool CanCheckSight(const SightCheck& aCheck, ActorLife aLocal);
[[nodiscard]] bool AcceptSight(PlayerId aSender, const ActorFacts& aPlayer, const SightCheck& aPending,
                               const SightReport& aReply);
[[nodiscard]] bool SightTimedOut(uint64_t aNow, uint64_t aSince);
[[nodiscard]] bool SightIdle(uint64_t aNow, uint64_t aUsed);
[[nodiscard]] bool RenewSight(uint64_t aNow, uint64_t aSent, uint64_t aUsed);

[[nodiscard]] bool AcceptWatch(const CopyView& aView, bool aActive, const SightCheck& aCheck,
                               const SightWatch* apPrevious);
[[nodiscard]] bool RetainWatch(const SightWatch& aWatch, ActorLife aLocal, uint64_t aNow);
struct SightReading
{
    bool read{};
    std::optional<ActorKey> binding;
};
[[nodiscard]] SightReading ReadSightTarget(const CopyView& aView, SightTarget aTarget);
[[nodiscard]] std::optional<bool> LocalSight(const ScriptView& aView, SightQuestion aQuestion,
                                             bool aLocal, std::optional<ScriptPost> aClosed);
[[nodiscard]] SightCamera ReadCamera(const SightCamera& aCamera, const ScriptMember& aMember, SightTarget aTarget);
[[nodiscard]] std::optional<bool> CameraAnswer(const SightCamera& aCamera, PlayerId aSender,
                                               const ActorFacts& aPlayer, const SightReport& aReply);
[[nodiscard]] bool RetainCamera(const SightCamera& aCamera, const ScriptView& aView, uint64_t aNow);

struct CameraUpdate
{
    SightCamera camera;
    bool send{}, issue{};
};
[[nodiscard]] CameraUpdate PollCamera(SightCamera aCamera, uint64_t aNow, ActionId aNext);

struct SightDeadline
{
    uint64_t since{};
    std::optional<bool> answer;
};
[[nodiscard]] SightDeadline AwaitSight(std::optional<uint64_t> aSince, uint64_t aNow);
} // namespace Coop
