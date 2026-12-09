#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace DialogueMenuPolicy
{
// The SWF's eMenuState (DialogueMenu.as): a start's greeting, its list shown, or an option clicked while the NPC answers.
constexpr double kShowGreeting = 0;
constexpr double kTopicListShown = 1;
constexpr double kTopicClicked = 2;

// FromGreeting: a menu that joined while the NPC answers sits in SHOW_GREETING, where Tab only skips the line
// (onCancelPress): it goes to TOPIC_CLICKED, as every other menu is while the NPC answers.
enum class PickedDisplay : uint8_t { Ignore, Animate, ReplaceText, FromGreeting };

constexpr PickedDisplay DisplayPicked(double aMenuState) noexcept
{
    return aMenuState == kTopicListShown ? PickedDisplay::Animate
         : aMenuState == kTopicClicked   ? PickedDisplay::ReplaceText
         : aMenuState == kShowGreeting   ? PickedDisplay::FromGreeting
                                         : PickedDisplay::Ignore;
}

// A row as the menu draws it (51515): its topic's text and colour (the Dialogue constructor 35254: neverSaid from the
// line's saidOnce), never its line. A random topic's other line in a new build (35285 after a greeting) can draw the
// same row; refilled, the menu would take no pick for 750 ms (its voice ready).
struct ShownRow
{
    uint32_t Topic{};
    std::string Text;
    bool NeverSaid{};

    bool operator==(const ShownRow&) const noexcept = default;
};

constexpr bool NeedsRefill(bool aOptionsChanged, bool aListShown, bool aResuming = false) noexcept
{
    return aResuming || aOptionsChanged || !aListShown;
}

// What the list hook did with the engine's show (52857): shown, held until the party's list comes, or skipped because
// the menu shows the party's list already.
enum class EngineShow : uint8_t { Shown, Held, AlreadyShown };

// The SWF's pick lock (DialogueMenu.as bAllowProgress): false in a new menu, false for 750 ms after each voice ready
// (StartProgressTimer, iAllowProgressTimerID), then true until a pick or skip takes it (onItemSelect).
enum class PickLock : uint8_t { Unarmed, Running, Open, Spent };

constexpr PickLock PickLockOf(bool aAllowProgress, bool aArmed, bool aPickedSinceVoiceReady) noexcept
{
    return aAllowProgress ? PickLock::Open : !aArmed ? PickLock::Unarmed : aPickedSinceVoiceReady ? PickLock::Spent : PickLock::Running;
}

// The voice ready right after an engine's show (35285, 35290: 52858) restarts the lock. It passes with a list that
// showed, or to a menu waiting for one; a held show's list sends its own once it shows.
constexpr bool PassesVoiceReady(EngineShow aShow, PickLock aLock) noexcept
{
    return aShow == EngineShow::Shown || aLock == PickLock::Unarmed || aLock == PickLock::Spent;
}

// The host's player talking to an NPC (24715): the engine's own talk, a join of the conversation under way, or nothing
// while its speaker says a goodbye (a menu shown then ends it mid-line: 51515 on forceGoodbye).
enum class HostTalk : uint8_t { Engine, Join, Ignore };

constexpr HostTalk DecideHostTalk(bool aMenuOpen, bool aConversation, bool aIsSpeaker, bool aSayingGoodbye) noexcept
{
    return aMenuOpen || !aConversation || !aIsSpeaker ? HostTalk::Engine : aSayingGoodbye ? HostTalk::Ignore : HostTalk::Join;
}

// A list the host offers as a step: one its engine shows (52857), or the open's, unless the line said continues on its
// own (Invisible Continue: 35285 says the first choice, showing no list).
constexpr bool OffersList(bool aEngineShowed, bool aContinued) noexcept
{
    return aEngineShowed || !aContinued;
}

// The speaker's body would not turn only for the engine's rule that, talking to this game's player, it turns to that
// player alone (Character::ShouldRotateToTrack 38011): its target is the talker the host names instead.
constexpr bool AskTurnForTalker(bool aTurns, bool aTalkingToPlayer, bool aSpeaker, uint32_t aTarget, uint32_t aTalker) noexcept
{
    return !aTurns && aTalkingToPlayer && aSpeaker && aTalker && aTarget == aTalker;
}

// A highlight this game's menu moved (re/systems/dialogue.md, "The mouse"): with the cursor moving it is a hover, this
// menu's own; else W, S or the wheel moved it. A heuristic: the cursor and the SWF's rollover may be a frame apart.
enum class HighlightMove : uint8_t { Send, Local };
constexpr uint32_t kHoverFrames = 2;

constexpr HighlightMove OnHighlightMoved(uint32_t aFramesSinceCursorMoved) noexcept
{
    return aFramesSinceCursorMoved <= kHoverFrames ? HighlightMove::Local : HighlightMove::Send;
}

// A list's first highlight: the menu's fill moved nobody's (told only when not the top), unless the mouse put it there
// (now, or a hover the same step's list refresh kept).
constexpr HighlightMove OnFirstHighlight(uint32_t aIndex, uint32_t aFramesSinceCursorMoved, bool aHovered) noexcept
{
    return aIndex == 0 || aHovered ? HighlightMove::Local : OnHighlightMoved(aFramesSinceCursorMoved);
}

// The rows' rollover held from the bridge's recentring until the cursor moves: a row sliding under a resting cursor
// takes nothing (dialogue.md, "The mouse").
struct RolloverHold
{
    using Cursor = std::optional<std::pair<float, float>>;
    Cursor At;
    bool Held = false;

    void Recentred(const Cursor& acCursor) noexcept
    {
        At = acCursor;
        Held = true;
    }
    // True when the hold ends here (the cursor moved since the recentring).
    bool Release(const Cursor& acCursor) noexcept
    {
        if (!Held || At == acCursor)
            return false;
        Held = false;
        return true;
    }
};

// Asks the engine's first-option cursor (FirstOption 35267, which moves the picked option) leaving the picked option
// as it was: the next list build takes its choices from it (dialogue.md, "A start during the NPC's last line").
template <class TPicked, class TAsk> bool AskKeepingPicked(TPicked& aPicked, TAsk&& aAsk)
{
    const TPicked cPicked = aPicked;
    const bool cAnswer = std::forward<TAsk>(aAsk)();
    aPicked = cPicked;
    return cAnswer;
}

// Actor::CanTalkToPlayer (37469), the Talk prompt and talking by activation: the engine's answer, but never to another
// player's character.
constexpr bool TalksToPlayer(bool aEngineSays, bool aOtherPlayer) noexcept
{
    return aEngineSays && !aOtherPlayer;
}

// Whether the dialogue menu closing ends the conversation: never while a picker's menu suspends it (PickerMenus), nor
// on the host's game, which runs it without its menu.
constexpr bool CloseEndsConversation(bool aRunsWithoutMenu, bool aSuspended, bool aConversation) noexcept
{
    return !aSuspended && (!aRunsWithoutMenu || !aConversation);
}
}
