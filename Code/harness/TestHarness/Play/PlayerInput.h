#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace TestHarness::Controls
{
enum class Button : uint8_t
{
    Right,
    Left,
    Ready,
    Sneak,
    Forward,
    Shout,
    Activate,
    Back,
    StrafeLeft,
    StrafeRight,
    Sprint,
    Count
};

[[nodiscard]] std::optional<Button> ButtonByName(std::string_view aName);
[[nodiscard]] bool Down(Button aButton);
// Seconds held, or no value if the input system could not dispatch.
[[nodiscard]] std::optional<float> Set(Button aButton, bool aDown);
[[nodiscard]] bool MoveMouse(int32_t aX, int32_t aY);
void WatchDevices(bool aActive);
void PollButtons();
void ReleaseButtons();

using Position = std::array<float, 3>;
[[nodiscard]] std::optional<Position> ReferencePlace(uint32_t aForm);
[[nodiscard]] std::optional<std::array<float, 2>> PlayerAngles();
[[nodiscard]] bool ActorTarget(uint32_t aForm);
[[nodiscard]] bool TakesInput();
[[nodiscard]] int32_t CharacterState();
[[nodiscard]] uint32_t Grabbed();
} // namespace TestHarness::Controls
