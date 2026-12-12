#pragma once
#include <memory>

namespace Coop
{
struct GameInput;
struct InventoryPort;
namespace Runtime
{
void ConnectHooks();
void Stop();
[[nodiscard]] bool Ready();
[[nodiscard]] InventoryPort& Inventory();
void Attach(std::shared_ptr<GameInput> aInput);
} // namespace Runtime
} // namespace Coop
