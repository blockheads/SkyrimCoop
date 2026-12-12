#pragma once
#include <adapters/Animation/ClipStatus.h>
#include <cstddef>
#include <memory>

namespace Coop
{
struct GameInput;
struct GamePorts;
namespace Runtime
{
[[nodiscard]] Native::ClipStatus PendingClips();
void ConnectHooks();
void PreparingLoad(bool aBeforeRevert = false);
void Stop();
[[nodiscard]] std::size_t PendingDeletions();
[[nodiscard]] bool NativeDeletionPending();
[[nodiscard]] bool FinishNativeJobs();
[[nodiscard]] bool Ready();
[[nodiscard]] GamePorts Ports();
void Attach(std::shared_ptr<GameInput> aInput);
} // namespace Runtime
} // namespace Coop
