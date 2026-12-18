#pragma once
#include <string>

namespace TestHarness
{
// A return address as module+offset. Resolve between frames, never under an engine lock.
[[nodiscard]] std::string StackFrame(void* apAddress);
} // namespace TestHarness
