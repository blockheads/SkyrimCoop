#pragma once

#include <cstdint>

namespace Net
{
// How long a connection may go unanswered before it is known lost, on every transport. A game services no network
// during a load screen (docs/requirements/features/session.md, after R6).
inline constexpr uint32_t kSilenceMs = 30'000;
} // namespace Net
