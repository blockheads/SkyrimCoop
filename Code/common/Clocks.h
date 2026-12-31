#pragma once

#include <chrono>
#include <cstdint>

namespace Coop
{
// Milliseconds on a clock that never jumps, for waits and deadlines.
[[nodiscard]] inline uint64_t SteadyMs()
{
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

// The wall clock. Two games on one computer read the same one, so their traces line up.
[[nodiscard]] inline int64_t WallMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

[[nodiscard]] inline int64_t WallUs()
{
    using namespace std::chrono;
    return duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
}
} // namespace Coop
