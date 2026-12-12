#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace Ui
{
struct PartyMember
{
    std::string name;
    bool host{};
    int level{};
    float health{-1.f}; // Fraction of maximum, -1 while absent.
};

struct ChatEntry
{
    std::string name, text;
    bool system{}, perished{};
    // Keep the original receipt time across publications so closed chat can expire.
    std::chrono::steady_clock::time_point at{std::chrono::steady_clock::now()};
};

struct Choice
{
    std::string name, source;
};

struct JoinPanel
{
    bool visible{};
    std::string state{"idle"};
    float progress{-1.f};
    std::string reason, message;
    std::vector<std::string> details;
    std::vector<Choice> choices;

    // Match the controls present in join.rml.
    [[nodiscard]] bool Picker() const noexcept
    {
        return visible && state == "choosing_character";
    }
    [[nodiscard]] bool Buttons() const noexcept
    {
        return Picker() || (visible && (state == "refused" || state == "ended"));
    }
};

struct DeathPanel
{
    bool visible{};
    std::string name, status;
    int leashSeconds{};
};

struct Cursor
{
    int x{}, y{}; // Back-buffer pixels.
    bool operator==(const Cursor&) const = default;
};

// A complete view, including the other players and recent chat in arrival order.
struct Snapshot
{
    // Change when replacing the session or actionable panel (including the choice list).
    // Routine frame updates keep this value. Discard intents for a previous revision.
    uint64_t revision{};
    std::vector<PartyMember> party;
    std::vector<ChatEntry> chat;
    JoinPanel join;
    DeathPanel death;
    bool connected{}, hudVisible{}, onlyHudOpen{}, spectating{};
    std::optional<Cursor> cursor;
};

struct Button
{
    enum class Device
    {
        Keyboard,
        Mouse
    };
    Device device{};
    uint32_t code{}; // DirectInput scan code or mouse button number.
    bool press{}, release{}; // Both false for a held button.
};

struct SubmitChat
{
    uint64_t revision{};
    std::string text; // As typed, including any leading slash.
};

struct PickCharacter
{
    uint64_t revision{};
    size_t row{}; // Zero-based index in join.choices.
};

struct Back
{
    uint64_t revision{};
};

struct CycleSpectator
{
    uint64_t revision{};
    int direction{}; // -1 previous, +1 next.
};

using Intent = std::variant<SubmitChat, PickCharacter, Back, CycleSpectator>;
} // namespace Ui
