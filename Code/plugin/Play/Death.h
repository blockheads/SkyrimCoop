#pragma once
#include <memory>

namespace Coop
{
struct GameInput;
namespace Native
{
class PlayerDeath;
}
namespace Runtime
{
void ConnectDeath(Native::PlayerDeath& aDeath, std::shared_ptr<GameInput> (*aInput)());
}
} // namespace Coop
