#pragma once

namespace Coop::Native
{
// A menu can be up with no playable world, or during replacement of a loaded cell.
[[nodiscard]] bool InWorld();
} // namespace Coop::Native
