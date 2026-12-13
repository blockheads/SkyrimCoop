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
// A null return requires a same-frame unload attempt. Otherwise keep the frame driver running.
[[nodiscard]] const char* PrepareUnload();
} // namespace Coop::Runtime
