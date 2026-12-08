#pragma once

#include <NoCopyMove.h>
#include <scripts/RoutedCallEvent.h>
#include <Misc/BSScript.h>
#include <scripts/PartyNatives.h>

#include <cstdint>
#include <optional>
#include <vector>
#include <ScopedSet.h>

namespace PartyNatives
{
// A controls call running on a thread: whose holds it makes, and what it asked ControlMap for.
struct ControlsCall
{
    uint32_t Holder = 0;
    uint32_t Asked = 0;
    bool Enable = false; // its last ToggleControls gave back
};

// Around a native's call in a stack run for aCause (GuestScripts' cause: a guest, this game's player 0x14, a mirrored
// tag, 0 for none) and maybe the story: where it runs (PartyRules::RouteOf, docs/design/party-calls.md). On the host's
// game, a guest's world change; on the game of the guest whose action ran it, a native on the player; or here and on
// every other game (RoutedCallEvent), after it ran. A controls call is held for its game's cutscene: giving back gives
// back only what no other game's cutscene still holds here.
class Scope
{
  public:
    // aTimer: the stack answers a timer its player's stack set (GuestScripts::Cause::Timer).
    Scope(BSScript::IFunction* apFunction, BSScript::Stack* apStack, BSScript::IVirtualMachine* apVm, uint32_t aCause,
          bool aStory, bool aTimer = false, bool aStartup = false) noexcept;
    ~Scope() noexcept;

    NO_COPY_MOVE(Scope);

    // The native ran here with aResult in aStack: a latent party call's original keys its copies by its stack (the
    // host's box), and another game's latent call here starts waiting for its original's result; a body's call (a
    // MoveTo) ends where it runs.
    void Ran(BSScript::CallResult aResult, uint32_t aStackId) noexcept;

    // A question with no player's action is put to these players, in order (rule 3; PartyRules::PlayersToAsk): a
    // yes/no one until one says yes. Empty: asked as called.
    [[nodiscard]] const std::vector<uint32_t>& Asks() const noexcept
    {
        return m_asks;
    }

    // The native does not run here: it went to another game, or runs on this game's player instead.
    [[nodiscard]] std::optional<BSScript::CallResult> Result() const noexcept
    {
        return m_result;
    }

  private:
    uint32_t m_cause = 0;
    bool m_story = false;
    bool m_timer = false;
    bool m_startup = false;
    std::optional<ControlsCall> m_controls;
    std::optional<ScopedSet<ControlsCall*>> m_call; // this call, the one controls natives under it see
    std::optional<RoutedCallEvent> m_event;
    std::optional<LocalCall> m_onThisPlayer;
    std::optional<BSScript::CallResult> m_result;
    bool m_progressed = false; // a progression call runs here: this player's record changes
    bool m_body = false;       // a body's move or idle: each game's copy waits for its own (a MoveTo), never the original
    std::vector<uint32_t> m_asks;

    [[nodiscard]] PartyRules::CallFacts FactsOf(BSScript::IFunction* apFunction, const BSScript::Stack& acStack) const noexcept;
};
} // namespace PartyNatives
