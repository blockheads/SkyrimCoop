#include <Ui/UiInput.h>

#include <ChatMessageTypes.h>
#include <algorithm>
#include <iterator>
#include <utility>
#include <windows.h>

namespace
{
constexpr uint32_t cEscape = 0x01;
constexpr uint32_t cKey1 = 0x02;
constexpr uint32_t cKey9 = 0x0A;
constexpr uint32_t cBackspace = 0x0E;
constexpr uint32_t cEnter = 0x1C;
constexpr uint32_t cLeftShift = 0x2A;
constexpr uint32_t cRightShift = 0x36;
constexpr uint32_t cNumpadEnter = 0x9C;
constexpr uint32_t cUp = 0xC8;
constexpr uint32_t cLeftArrow = 0xCB;
constexpr uint32_t cRightArrow = 0xCD;
constexpr uint32_t cDown = 0xD0;
constexpr uint32_t cLeftButton = 0;
constexpr uint32_t cRightButton = 1;

bool IsEnter(uint32_t aCode) noexcept
{
    return aCode == cEnter || aCode == cNumpadEnter;
}

int CycleDirection(const Ui::Button& acButton) noexcept
{
    const bool cMouse = acButton.device == Ui::Button::Device::Mouse;
    if (acButton.code == (cMouse ? cLeftButton : cRightArrow))
        return 1;
    if (acButton.code == (cMouse ? cRightButton : cLeftArrow))
        return -1;
    return 0;
}

// The text a key types with the player's keyboard layout and shift (as skymp's InputConverter).
std::string TypedText(uint32_t aScanCode, bool aShift) noexcept
{
    const HKL cLayout = GetKeyboardLayout(0);
    const UINT cVirtualKey = MapVirtualKeyExW(aScanCode, MAPVK_VSC_TO_VK_EX, cLayout);
    BYTE state[256]{};
    if (aShift)
        state[VK_SHIFT] = 0x80;
    if (GetKeyState(VK_CAPITAL) & 1)
        state[VK_CAPITAL] = 0x01;
    wchar_t typed[8]{};
    const int cCount = ToUnicodeEx(cVirtualKey, aScanCode, state, typed, int(std::size(typed)), 0, cLayout);
    if (cCount <= 0 || typed[0] < 0x20)
        return {};
    char utf8[32]{};
    const int cBytes = WideCharToMultiByte(CP_UTF8, 0, typed, cCount, utf8, int(sizeof(utf8)), nullptr, nullptr);
    return std::string(utf8, static_cast<size_t>(std::max(cBytes, 0)));
}

// Removes the last character (a whole UTF-8 sequence).
void PopCharacter(std::string& aText) noexcept
{
    while (!aText.empty() && (uint8_t(aText.back()) & 0xC0) == 0x80)
        aText.pop_back();
    if (!aText.empty())
        aText.pop_back();
}
} // namespace

void UiInput::CloseChat() noexcept
{
    m_pending.open = false;
    m_pending.draft.clear();
}

bool UiInput::TakePanel(const Ui::Button& acButton) noexcept
{
    using enum Action::Kind;
    const uint32_t cCode = acButton.code;
    if (acButton.device == Ui::Button::Device::Mouse)
    {
        if (cCode != cLeftButton)
            return false;
        if (acButton.press || acButton.release)
            m_pending.actions.push_back({acButton.press ? MouseDown : MouseUp});
        return true;
    }

    Action action{Back};
    if (m_picker && (cCode == cUp || cCode == cDown))
        action = {Move, cCode == cUp ? -1 : 1};
    else if (m_picker && cCode >= cKey1 && cCode <= cKey9)
        action = {Pick, static_cast<int>(cCode - cKey1)};
    else if (m_picker && IsEnter(cCode))
        action = {Enter};
    else if (cCode != cEscape)
        return false;

    if (acButton.press)
        m_pending.actions.push_back(action);
    return true;
}

bool UiInput::Take(std::span<const Ui::Button> aButtons, const Ui::Snapshot& acLatest,
                   std::vector<Ui::Intent>& aIntents) noexcept
{
    std::scoped_lock lock(m_lock);
    // A menu can take over between frames. New controls start taking input once drawn.
    const bool cCurrent = m_revision == acLatest.revision;
    const bool cGameplay = cCurrent && acLatest.onlyHudOpen && !m_buttons && !acLatest.join.Buttons();
    const bool cChat = cGameplay && acLatest.content.connected && m_chatAvailable;
    if (!cChat)
        CloseChat();

    bool closed = false;
    bool taken = m_pending.open; // Includes chains with no button events.
    for (const auto& cButton : aButtons)
    {
        const bool cKeyboard = cButton.device == Ui::Button::Device::Keyboard;
        const uint32_t cCode = cButton.code;
        if (cKeyboard && cCode == cLeftShift)
            m_leftShift = !cButton.release;
        if (cKeyboard && cCode == cRightShift)
            m_rightShift = !cButton.release;

        if (closed)
            continue; // Only track modifiers for the rest of the chain that closed chat.
        if (cCurrent && acLatest.join.cancelWait && !m_pending.open && cKeyboard && cCode == cEscape)
        {
            if (cButton.press)
                aIntents.emplace_back(Ui::Back{m_revision});
            taken = true;
            continue;
        }
        if (cCurrent && m_buttons && acLatest.join.Buttons() && TakePanel(cButton))
        {
            taken = true;
            continue;
        }
        if (cGameplay && !m_pending.open && m_spectating && acLatest.content.spectating)
        {
            if (const int cDirection = CycleDirection(cButton))
            {
                if (cButton.press)
                    aIntents.emplace_back(Ui::CycleSpectator{cDirection});
                taken = true;
                continue;
            }
        }
        if (!cChat || !cKeyboard || !cButton.press)
            continue;
        if (!m_pending.open)
        {
            if (IsEnter(cCode))
            {
                m_pending.open = true;
                taken = true;
            }
            continue;
        }

        if (IsEnter(cCode) || cCode == cEscape)
        {
            if (IsEnter(cCode) && !m_pending.draft.empty())
                aIntents.emplace_back(Ui::SubmitChat{std::move(m_pending.draft)});
            CloseChat();
            closed = true;
        }
        else if (cCode == cBackspace)
            PopCharacter(m_pending.draft);
        else
        {
            const auto cText = TypedText(cCode, m_leftShift || m_rightShift);
            if (m_pending.draft.size() + cText.size() <= kChatMaxLength)
                m_pending.draft += cText;
        }
    }
    // Do not drive the old world or its main menu through a waiting guest's chat screen.
    return taken || acLatest.content.death.waiting;
}

UiInput::Frame UiInput::Read(const Ui::Snapshot& acShown, bool aChatLoaded, bool aJoinLoaded) noexcept
{
    std::scoped_lock lock(m_lock);
    const bool cPicker = aJoinLoaded && acShown.join.Picker();
    const bool cButtons = aJoinLoaded && acShown.join.Buttons();
    if (m_revision != acShown.revision || m_buttons != cButtons || m_picker != cPicker)
        m_pending.actions.clear();

    m_chatAvailable = aChatLoaded && acShown.content.connected && acShown.onlyHudOpen && !cButtons;
    if (!m_chatAvailable || m_revision != acShown.revision)
        CloseChat();
    m_revision = acShown.revision;
    m_buttons = cButtons;
    m_picker = cPicker;
    m_spectating = acShown.content.spectating && acShown.onlyHudOpen;
    return {m_pending.open, m_pending.draft, std::exchange(m_pending.actions, {})};
}

void UiInput::Reset() noexcept
{
    std::scoped_lock lock(m_lock);
    m_pending = {};
    m_chatAvailable = m_buttons = m_picker = m_spectating = false;
    m_leftShift = m_rightShift = false;
}
