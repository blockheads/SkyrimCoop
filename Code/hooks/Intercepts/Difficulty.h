#pragma once
#include <cstdint>

struct Setting;

namespace Hooks
{
struct DifficultyCallbacks
{
    int32_t (*before)(int32_t aChoice) noexcept = nullptr;
    void (*after)() noexcept = nullptr;
    bool (*forWrite)(const Setting& aSetting, Setting& aCopy) noexcept = nullptr;
};

// Callback tables have static lifetime. Pass nullptr to resume ordinary settings handling.
void SetDifficultyCallbacks(const DifficultyCallbacks* apCallbacks) noexcept;
} // namespace Hooks
