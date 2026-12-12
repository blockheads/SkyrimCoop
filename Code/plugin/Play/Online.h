#pragma once
#include <string_view>

namespace Coop::Runtime
{
class NewCharacter;
[[nodiscard]] NewCharacter& Creator();
[[nodiscard]] std::string_view SessionProblem() noexcept;
void InstallOnline();
void OnlineFrame();
[[nodiscard]] bool OnlineBusy();
[[nodiscard]] bool StopOnline();
} // namespace Coop::Runtime
