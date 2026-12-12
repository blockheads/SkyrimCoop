#pragma once
#include <cstdint>
#include <string_view>

namespace Coop
{
// A GLOB in the plugin table. Save-file global data blocks are a different namespace.
struct GlobalReading
{
    uint32_t form{};
    float value{};
    bool constant{}, calendar{}, personal{};
    [[nodiscard]] bool Mutable() const;
    [[nodiscard]] bool Shared() const;
    [[nodiscard]] bool Progress(bool aKnown, float aBefore) const;
    [[nodiscard]] bool Changed(float aPrevious) const;
    [[nodiscard]] static bool CharacterCounter(std::string_view aEditorId, bool aBeastPoints);
};

struct GlobalWrite
{
    uint32_t form{};
    bool personal{};
};
} // namespace Coop
