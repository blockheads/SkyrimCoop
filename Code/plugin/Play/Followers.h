#pragma once
#include <memory>
#include <optional>

struct TESObjectREFR;
namespace Coop
{
struct GameInput;
namespace Native
{
class Companions;
class Conversations;
}
namespace Runtime
{
void ConnectFollowers(Native::Companions& aParty, Native::Conversations& aDialogue,
                      std::shared_ptr<GameInput> (*aInput)());
[[nodiscard]] std::optional<bool> PressFollower(TESObjectREFR* apTarget);
} // namespace Runtime
} // namespace Coop
