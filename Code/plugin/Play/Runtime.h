#pragma once
#include <adapters/Animation/ClipStatus.h>
#include <memory>

namespace Coop
{
struct GameInput;
struct GamePorts;
namespace Runtime
{
[[nodiscard]] Native::ClipStatus PendingClips();
void ConnectHooks();
void PreparingLoad();
void Stop();
[[nodiscard]] bool NativeDeletionPending();
[[nodiscard]] bool FinishNativeJobs();
[[nodiscard]] bool Ready();
[[nodiscard]] GamePorts Ports();
void Attach(std::shared_ptr<GameInput> aInput);
} // namespace Runtime
} // namespace Coop
