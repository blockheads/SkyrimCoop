#pragma once
#include <cstdint>
#include <optional>

struct BGSSaveFormBuffer;
struct BGSLoadFormBuffer;
struct TESForm;

namespace Hooks
{
struct FormIdCallbacks
{
    bool (*write)(BGSSaveFormBuffer*, uint64_t, const TESForm*);
    std::optional<bool> (*read)(BGSLoadFormBuffer*, uint32_t&);
};
void SetFormIdCallbacks(FormIdCallbacks aCallbacks);
} // namespace Hooks
