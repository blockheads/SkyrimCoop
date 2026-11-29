#include <core/PlayerDeathEvent.h>
#include <core/World.h>
#include <Ui/UiInput.h>

#include <BSInput/InputEvent.h>
#include <Interface/FxDelegateArgs.h>
#include <Interface/IMenu.h>
#include <Interface/UI.h>

namespace
{
constexpr uint32_t cLeftShift = 0x2A;
constexpr uint32_t cRightShift = 0x36;
constexpr uint32_t cLeftArrow = 0xCB;
constexpr uint32_t cRightArrow = 0xCD;

constexpr uint32_t cLeftButton = 0;
constexpr uint32_t cRightButton = 1;

bool s_available = false;
bool s_spectating = false;
bool s_open = false;
bool s_shift = false;
std::vector<UiInput::Key> s_keys;
bool s_buttons = false;
bool s_picker = false;
std::vector<uint32_t> s_picks;
int s_moves = 0;
bool s_enter = false;
// DirectInput's 1 to 9 keys, Up and Down.
constexpr uint32_t cKey1 = 0x02;
constexpr uint32_t cKey9 = 0x0A;
constexpr uint32_t cUp = 0xC8;
constexpr uint32_t cDown = 0xD0;
std::vector<bool> s_clicks;
bool s_escape = false;
// Gameplay: nothing up but the HUD (no menu, console, dialogue or loading screen takes the keys).
bool OnlyHudOpen() noexcept
{
    UI* pUI = UI::Get();
    if (!pUI)
        return false;
    for (IMenu* pMenu : pUI->menuStack)
    {
        const BSFixedString* pName = pUI->LookupMenuNameByInstance(pMenu);
        if (!pName || !pName->Is("HUD Menu"))
            return false;
    }
    return true;
}
} // namespace

namespace UiInput
{
bool IsHudVisible() noexcept
{
    return GetHudVisibility().AllowsParty();
}

Ui::HudVisibility GetHudVisibility() noexcept
{
    Ui::HudVisibility state;
    UI* pUI = UI::Get();
    if (!pUI)
        return state;
    state.MenuSystemVisible = pUI->menuSystemVisible;
    state.HudMenuOpen = pUI->GetMenuOpen("HUD Menu");
    IMenu* pHud = state.HudMenuOpen ? pUI->FindMenuByName("HUD Menu") : nullptr;
    state.MovieReady = pHud && pHud->uiMovie;
    for (const IMenu* pMenu : pUI->menuStack)
        if (pMenu && pMenu != pHud &&
            (pMenu->uiMenuFlags &
             (IMenu::kPausesGame | IMenu::kUsesMenuContext | IMenu::kModal | IMenu::kApplicationMenu)))
            state.BlockingMenu = true;

    if (!state.MovieReady)
        return state;

    // HUDMenu.ShowElements sets Health._visible from the native HUD mode. The health meter's
    // own damage/regen animation is inside this clip, so full player health does not hide our
    // party notifications. Read primitive booleans only; no managed Scaleform values are retained.
    const auto read = [&](const char* pPath) -> std::optional<bool> {
        GFxValue value{};
        if (pHud->uiMovie->GetVariable(&value, pPath) && (value.type & GFxValue::kTypeMask) == GFxValue::kBoolean)
            return value.value.boolean;
        return std::nullopt;
    };
    state.RootVisible = read("_root._visible");
    state.HudClipVisible = read("_root.HUDMovieBaseInstance._visible");
    state.HealthClipVisible = read("_root.HUDMovieBaseInstance.Health._visible");
    // A replacement HUD without these clips still follows the engine's global/menu visibility.
    return state;
}

bool Take(const InputEvent* apChain) noexcept
{
    bool enter = false;
    bool buttons = false;
    for (const InputEvent* pEvent = apChain; pEvent; pEvent = pEvent->pNext)
    {
        if (pEvent->eventType != InputEvent::kButton)
            continue;
        const auto& cButton = *reinterpret_cast<const ButtonEvent*>(pEvent);
        if (s_spectating && !s_open && !s_buttons && OnlyHudOpen())
        {
            // A downed player's spectator cycle: a left click or the right arrow the next standing player, the others back.
            int direction = 0;
            if (pEvent->device == InputEvent::kMouse && (cButton.idCode == cLeftButton || cButton.idCode == cRightButton))
                direction = cButton.idCode == cLeftButton ? 1 : -1;
            if (pEvent->device == InputEvent::kKeyboard && (cButton.idCode == cLeftArrow || cButton.idCode == cRightArrow))
                direction = cButton.idCode == cRightArrow ? 1 : -1;
            if (direction)
            {
                if (cButton.IsPress())
                    World::Runner().Trigger(SpectateCycleEvent{direction});
                buttons = true;
                continue;
            }
        }
        if (s_buttons && pEvent->device == InputEvent::kMouse && cButton.idCode == cLeftButton)
        {
            if (cButton.IsPress() || cButton.IsRelease())
                s_clicks.push_back(cButton.IsPress());
            buttons = true;
            continue;
        }
        if (pEvent->device != InputEvent::kKeyboard)
            continue;
        if (s_buttons && !s_open && cButton.idCode == cEscape)
        {
            s_escape |= cButton.IsPress();
            buttons = true;
            continue;
        }
        if (s_picker && !s_open &&
            ((cButton.idCode >= cKey1 && cButton.idCode <= cKey9) || cButton.idCode == UiInput::cEnter ||
             cButton.idCode == UiInput::cNumpadEnter || cButton.idCode == cUp || cButton.idCode == cDown))
        {
            if (cButton.IsPress())
            {
                if (cButton.idCode == cUp || cButton.idCode == cDown)
                    s_moves += cButton.idCode == cUp ? -1 : 1;
                else if (cButton.idCode == UiInput::cEnter || cButton.idCode == UiInput::cNumpadEnter)
                    s_enter = true;
                else
                    s_picks.push_back(cButton.idCode - cKey1);
            }
            buttons = true;
            continue;
        }
        if (cButton.idCode == cLeftShift || cButton.idCode == cRightShift)
            s_shift = !cButton.IsRelease();
        if (!cButton.IsPress())
            continue;
        if (s_open)
            s_keys.push_back({cButton.idCode, s_shift});
        else if (cButton.idCode == cEnter || cButton.idCode == cNumpadEnter)
            enter = true;
    }

    // A menu taking over (a dialogue, a loading screen) closes the chat and gets its input.
    const bool cGameplay = OnlyHudOpen();
    if (s_open && (!s_available || !cGameplay))
        CloseChat();
    if (!s_open && enter && s_available && cGameplay)
        s_open = true;
    return s_open || buttons;
}

void SetButtonsShown(bool aShown, bool aPicker) noexcept
{
    s_buttons = aShown;
    s_picker = aShown && aPicker;
    if (!aShown)
    {
        s_clicks.clear();
        s_escape = false;
    }
    if (!s_picker)
    {
        s_picks.clear();
        s_moves = 0;
        s_enter = false;
    }
}

int TakeMoves() noexcept
{
    return std::exchange(s_moves, 0);
}

bool TakeEnter() noexcept
{
    return std::exchange(s_enter, false);
}

std::vector<uint32_t> TakePicks() noexcept
{
    return std::exchange(s_picks, {});
}

std::vector<bool> TakeClicks() noexcept
{
    return std::exchange(s_clicks, {});
}

bool TakeEscape() noexcept
{
    return std::exchange(s_escape, false);
}

void SetSpectatorAvailable(bool aAvailable) noexcept
{
    s_spectating = aAvailable;
}

void SetChatAvailable(bool aAvailable) noexcept
{
    s_available = aAvailable;
}

bool IsChatOpen() noexcept
{
    return s_open;
}

void CloseChat() noexcept
{
    s_open = false;
    s_keys.clear();
}

std::vector<Key> TakeKeys() noexcept
{
    return std::exchange(s_keys, {});
}
} // namespace UiInput
