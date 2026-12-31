#pragma once

namespace Hooks
{
// Check after the delayed detours have been enabled.
[[nodiscard]] bool PairHooksReady() noexcept;
} // namespace Hooks
