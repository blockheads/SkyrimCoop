#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <string_view>

namespace Coop
{
// A GLOB in the plugin table. Save-file global data blocks are a different namespace.
enum class CounterRestore : uint8_t
{
    Reject,
    PreservePool,
    Write
};

struct GlobalReading
{
    uint32_t form{};
    float value{};
    bool constant{}, calendar{}, personal{}, beastPoints{};
    [[nodiscard]] bool Mutable() const;
    [[nodiscard]] bool Shared() const;
    [[nodiscard]] bool Progress(bool aKnown, float aBefore) const;
    [[nodiscard]] bool Changed(float aPrevious) const;
    [[nodiscard]] static bool CharacterCounter(std::string_view aEditorId, bool aBeastPoints);
};

// Only the IDs that fit in one character record. Shared-world filtering also sees the original personal write.
struct CounterIds
{
    std::set<uint32_t> forms;
    bool overflow{};
    [[nodiscard]] bool Learn(uint32_t aForm);
    void Seed(std::span<const uint32_t> aDefaults, const std::map<uint32_t, float>& aSaved,
              std::span<const uint32_t> aShared = {});
};

struct GlobalWrite
{
    uint32_t form{};
    bool personal{};
    float beastDelta{};
};
} // namespace Coop
