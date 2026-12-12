#pragma once
#include <memory>

namespace Coop
{
struct GameInput;
struct GamePorts;
namespace Runtime
{
void ConnectHooks();
void Stop();
[[nodiscard]] bool FinishFileJobs();
[[nodiscard]] bool Ready();
[[nodiscard]] GamePorts Ports();
void Attach(std::shared_ptr<GameInput> aInput);
} // namespace Runtime
} // namespace Coop
