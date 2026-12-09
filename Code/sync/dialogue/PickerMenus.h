#pragma once

#include <Structs/ScriptValue.h>

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

// A menu a line opens for the player who picked it: an item menu on another actor (barter, a follower's inventory;
// docs/design/shared-dialogue-place.md). It opens on that player's game once its dialogue menu is closed, the
// conversation kept (input stays with an open dialogue menu, re/systems/followers.md), and the host hears when it
// closed or never opened. Every game's, the host's own player's too (PickerMenuService does what it says).
class PickerMenus
{
  public:
    using Clock = std::chrono::steady_clock;
    // A call whose menu has not opened by then never will (its form gone, its open refused).
    static constexpr Clock::duration kGiveUp = std::chrono::seconds(5);

    enum class Step : uint8_t
    {
        kIdle,
        kHolding,  // the host's call waits for the dialogue menu to close
        kOpening,  // the call ran, its menu not open yet
        kOpen,     // the call's menu is up: the host is owed its close
        kOpenHere, // a menu this game's own script opened over the conversation: nobody to tell
    };

    // What the game does next.
    enum class Do : uint8_t
    {
        kNothing,
        kRefuse,  // a call while another menu is under way: the host hears that one closed at once
        kSuspend, // the dialogue menu closes, the conversation stays
        kRun,     // the dialogue menu is closed (the conversation stays): the call runs
        kRelease, // the call's menu closed or never opened: the host hears it, the dialogue menu comes back
        kResume,  // this game's own menu closed: the dialogue menu comes back
    };

    // The host's rule sent a menu call for this game's player.
    [[nodiscard]] Do Arrived(const ScriptCall& acCall, bool aDialogueMenuOpen, Clock::time_point aNow) noexcept;
    // The dialogue menu as it is after a menu closed, or after its close was asked.
    [[nodiscard]] Do DialogueMenu(bool aOpen) noexcept;
    // An engine menu opened or closed; aInConversation: this game is in the party's conversation.
    [[nodiscard]] Do Menu(std::string_view aName, bool aOpening, bool aInConversation) noexcept;
    // The give-up: a menu that never opens sends no event.
    [[nodiscard]] Do Tick(Clock::time_point aNow) noexcept;
    // The call did not run here (refused, a form not here): as if its menu never opened.
    [[nodiscard]] Do Failed() noexcept;
    // Offline: nobody to tell.
    void Forget() noexcept;

    [[nodiscard]] Step Current() const noexcept
    {
        return m_step;
    }
    // The last call the host sent; its self is the reference the host keeps for this player.
    [[nodiscard]] const ScriptCall& Call() const noexcept
    {
        return m_call;
    }
    // A menu a line opens on another actor (UI's names: BarterMenu, ContainerMenu, GiftMenu).
    [[nodiscard]] static bool IsPickerMenu(std::string_view aName) noexcept;

  private:
    Step m_step = Step::kIdle;
    ScriptCall m_call;
    std::string m_menu;
    Clock::time_point m_until;
};
