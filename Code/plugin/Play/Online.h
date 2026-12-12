#pragma once

namespace Coop::Runtime
{
class NewCharacter;
[[nodiscard]] NewCharacter& Creator();
void InstallOnline();
void OnlineFrame();
[[nodiscard]] bool OnlineBusy();
[[nodiscard]] bool StopOnline();
} // namespace Coop::Runtime
