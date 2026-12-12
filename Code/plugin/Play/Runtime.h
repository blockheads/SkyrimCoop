#pragma once
#include <adapters/Animation/ClipStatus.h>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <scripts/BodyTypes.h>
#include <vector>

namespace Coop
{
struct GameInput;
struct GamePorts;
namespace Runtime
{
[[nodiscard]] Native::ClipStatus PendingClips();
[[nodiscard]] uint64_t FollowRestarts();
void ConnectHooks();
void PreparingLoad(bool aBeforeRevert = false);
void Stop();
[[nodiscard]] std::size_t PendingDeletions();
[[nodiscard]] bool NativeDeletionPending();
[[nodiscard]] bool FinishNativeJobs();
[[nodiscard]] bool Ready();
[[nodiscard]] GamePorts Ports();
[[nodiscard]] std::vector<uint32_t> PersonalQuestIds();
[[nodiscard]] ScriptStatus PersonalScriptStatus();
void Attach(std::shared_ptr<GameInput> aInput);
} // namespace Runtime
} // namespace Coop
