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

    // The handler supplies the available controls. State is only a document binding.
    bool back{}, nativeMenu{}, cancelWait{};
    [[nodiscard]] bool Picker() const noexcept
    {
        return visible && !nativeMenu && !choices.empty();
    }
    [[nodiscard]] bool Buttons() const noexcept
    {
        return visible && !nativeMenu && (back || !choices.empty());
    }
};

struct DeathPanel
{
    bool visible{};
    std::string name, status;
    int leashSeconds{};
    bool waiting{};
};

struct Cursor
{
    int x{}, y{}; // Back-buffer pixels.
    bool operator==(const Cursor&) const = default;
};

// Supplied by the plugin. Include the other players and recent chat in arrival order.
struct Content
{
    std::vector<PartyMember> party;
    std::vector<ChatEntry> chat;
    DeathPanel death;
    bool connected{}, spectating{};
};

// Published as a unit, including the panel and native observations from the same update.
struct Snapshot
{
    Content content;
    uint64_t revision{};
    JoinPanel join;
    bool hudVisible{}, onlyHudOpen{}, guardGuest{};
    std::optional<Cursor> cursor;
};

struct Button
{
    enum class Device : uint8_t
    {
        Keyboard,
        Mouse
    };
    Device device{};
    uint32_t code{};         // DirectInput scan code or mouse button number.
    bool press{}, release{}; // Both false for a held button.
};

struct SubmitChat
{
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
    int direction{}; // -1 previous, +1 next.
};

using Intent = std::variant<SubmitChat, PickCharacter, Back, CycleSpectator>;

[[nodiscard]] inline bool StalePanelInput(const Intent& aIntent, uint64_t aRevision)
{
    if (const auto* pick = std::get_if<PickCharacter>(&aIntent))
        return pick->revision != aRevision;
    if (const auto* back = std::get_if<Back>(&aIntent))
        return back->revision != aRevision;
    return false;
}
} // namespace Ui
