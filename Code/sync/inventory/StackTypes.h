#pragma once
#include <cstdint>

namespace Coop
{
struct StackKey;

// One physical base form. Different created forms can have the same portable key.
struct StackCounts
{
    uint64_t base{};
    int32_t delta{};
    bool rolled{};
    [[nodiscard]] int32_t Total() const;
};

struct ListShare
{
    int32_t count{};
    int32_t remaining{};
};

// A null key is a real list whose metadata we cannot represent.
[[nodiscard]] ListShare CountList(int32_t aRemaining, int32_t aReported, const StackKey* apItem);
} // namespace Coop
