#pragma once

#include <cstdint>
#include <string_view>

namespace Coop
{
enum class SaveRequest : uint8_t
{
    Save,
    Autosave,
    Load,
    QueuedLoad
};

struct SaveDecision
{
    bool allowed{};
    bool clearFade{};
    std::string_view notice;
};

// The guest restriction spans arrival through exit. Only autosaves share a notice within a session.
[[nodiscard]] SaveDecision DecideSaveRequest(SaveRequest aRequest, bool aGuest, bool aToldAutosave) noexcept;

enum class GuestDeparture : uint8_t
{
    None,
    Quit,
    LostHost,
    FailedArrival
};
enum class ExitStep : uint8_t
{
    Playing,
    Wait,
    ReturnToMenu,
    Finished
};

struct ExitFacts
{
    bool loading{};
    bool requested{}; // 55490 already submitted for this departure.
    bool mainMenu{};
};

struct GuestExit
{
    ExitStep step;
    std::string_view reason;
};

// For a guest that entered play or has a pending departure. Keep the first cause until Finished.
[[nodiscard]] GuestExit DecideGuestExit(GuestDeparture aCause, ExitFacts aFacts) noexcept;
} // namespace Coop
