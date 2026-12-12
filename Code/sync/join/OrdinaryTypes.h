#pragma once
#include <cstdint>

namespace Coop
{
struct SaveStamp
{
    uint32_t volume{};
    uint64_t index{};
    uint64_t created{};
    uint64_t modified{};
    uint32_t size{};
    bool operator==(const SaveStamp&) const = default;
};

struct PairStamp
{
    SaveStamp game, side;
    bool operator==(const PairStamp&) const = default;
};
} // namespace Coop
