#pragma once
#include <memory>

struct TESObjectREFR;
namespace Coop
{
struct GameInput;
namespace Native
{
class PlayerDeath;
}
namespace Runtime
{
[[nodiscard]] bool PressPlayer(TESObjectREFR* apTarget, TESObjectREFR* apUser);
void ConnectDeath(Native::PlayerDeath& aDeath, std::shared_ptr<GameInput> (*aInput)());
}
} // namespace Coop
