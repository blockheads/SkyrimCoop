#include <Forms/TESTopic.h>
#include <Functions/Core.h>
#include <Interface/FxDelegateArgs.h>
#include <Interface/IMenu.h>
#include <Interface/MenuCursor.h>
#include <Interface/MenuOpenCloseEvent.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Dialogue/Conversations.h>
#include <algorithm>
#include <limits>

namespace Coop::Native
{
namespace
{
constexpr auto kMenu = "Dialogue Menu";
constexpr auto kState = "_root.DialogueMenu_mc.eMenuState";
constexpr auto kAnimating = "_root.DialogueMenu_mc.TopicList.bListAnimating";
constexpr double kGreeting = 0, kList = 1, kPicked = 2;
thread_local bool s_presenting;
thread_local const Conversation* s_opening;

GFxMovie* Movie()
{
    auto* ui = UI::Get();
    auto* menu = ui && ui->GetMenuOpen(kMenu) ? ui->FindMenuByName(kMenu) : nullptr;
    return menu ? menu->uiMovie : nullptr;
}

std::optional<double> ReadNumber(const GFxMovie& aMovie, const char* apPath)
{
    GFxValue value{};
    if (!aMovie.GetVariable(&value, apPath) || (value.type & GFxValue::kTypeMask) != GFxValue::kNumber)
        return {};
    return value.value.number;
}

GFxValue Number(double aNumber)
{
    GFxValue value{};
    value.type = GFxValue::kNumber;
    value.value.number = aNumber;
    return value;
}

GFxValue Boolean(bool aValue)
{
    GFxValue value{};
    value.type = GFxValue::kBoolean;
    value.value.boolean = aValue;
    return value;
}

CursorPosition Cursor()
{
    const auto* cursor = MenuCursor::Get();
    return cursor ? CursorPosition{{cursor->cursorPosX, cursor->cursorPosY}} : std::nullopt;
}

void Ready()
{
    ENGINE_FUNCTION(ready, 52858);
    const ScopedSet showing(s_presenting, true);
    ready();
}

bool Replace(MenuTopicManager& aManager, const Conversation& aCurrent)
{
    std::vector<MenuTopicManager::Dialogue*> options;
    for (const auto& row : aCurrent.rows)
    {
        const auto& line = row.line;
        auto* topic = Cast<TESTopic>(TESForm::GetById(line.topic));
        auto* info = Cast<TESTopicInfo>(TESForm::GetById(line.info));
        auto* option = aManager.BuildOption(topic, info);
        if (!option)
        {
            for (auto* built : options)
                MenuTopicManager::Destroy(built);
            return false;
        }
        option->topicText.Set(line.text.c_str());
        option->neverSaid = line.neverSaid;
        options.push_back(option);
    }
    aManager.SetOptions(options);
    return aManager.Options() == options;
}
} // namespace

void Conversations::Window(const MenuOpenCloseEvent& aEvent)
{
    const auto* name = aEvent.menuName.AsAscii();
    if (!name)
        return;
    auto close = WindowClose::Keep;
    if (aEvent.opening)
    {
        auto* ui = UI::Get();
        const auto* menu = ui ? ui->FindMenuByName(aEvent.menuName) : nullptr;
        constexpr uint32_t interactive = IMenu::kPausesGame | IMenu::kUsesMenuContext | IMenu::kModal |
                                         IMenu::kApplicationMenu | IMenu::kInventoryItemMenu | IMenu::kUsesCursor;
        close = m_decide.close(name, menu && (menu->uiMenuFlags & interactive));
    }
    std::lock_guard lock(m_windowLock);
    std::erase_if(m_windows, [name](const OtherMenu& aWindow) { return aWindow.name == name; });
    if (close != WindowClose::Keep)
        m_windows.push_back({name, close});
}

bool Conversations::Windows(bool aClose) const
{
    auto* ui = UI::Get();
    if (!ui || ui->closingAllMenus)
        return true;
    std::vector<OtherMenu> windows;
    {
        std::lock_guard lock(m_windowLock);
        windows = m_windows;
    }
    // Never walk a changing menu stack or hold our lock across a UI call.
    bool open = false;
    auto* queue = aClose ? UIMessageQueue::Get() : nullptr;
    for (auto it = windows.rbegin(); it != windows.rend(); ++it)
    {
        const BSFixedString name(it->name.c_str());
        if (!ui->GetMenuOpen(name))
            continue;
        open = true;
        if (!queue)
            break;
        const auto message = it->close == WindowClose::Hide ? UIMessage::kHide : UIMessage::kForceHide;
        queue->AddMessage(name, message, nullptr);
    }
    return open;
}

void Conversations::CloseWindows()
{
    Windows(true);
}

DialogueScreen Conversations::Screen()
{
    DialogueScreen screen;
    screen.otherMenu = Windows(false);
    const auto* ui = UI::Get();
    screen.open = ui && ui->GetMenuOpen(kMenu);
    auto* movie = screen.open ? Movie() : nullptr;
    if (!movie)
        return screen;
    screen.cursor = Cursor();
    if (m_rollover && m_cursor != screen.cursor)
    {
        movie->SetVariable(kAnimating, Boolean(false), 0);
        m_rollover = false;
    }
    const auto state = ReadNumber(*movie, kState);
    screen.ready = state == kGreeting || state == kList || state == kPicked;
    if (state == kList)
    {
        const auto row = ReadNumber(*movie, "_root.DialogueMenu_mc.TopicList.selectedEntry.topicIndex");
        if (row && *row >= 0 && *row < kDialogueRows)
            screen.highlight = static_cast<uint32_t>(*row);
    }
    return screen;
}

void Conversations::SeedMirror(MenuTopicManager& aManager)
{
    if (s_opening && !s_opening->rows.empty() && aManager.dialogueList && aManager.Options().empty())
        Replace(aManager, *s_opening);
}

bool Conversations::Open(const Conversation& aCurrent)
{
    const auto roster = m_roster.Read();
    const auto speaker = Resolve(aCurrent.speaker);
    if (!roster || !speaker.Get() || !speaker.Get()->currentProcess || !PlayerCharacter::Get() || m_closing)
        return false;
    if (roster->Mirror())
    {
        m_mirror = true;
        const ScopedSet opening(s_opening, &aCurrent);
        if (!Attach(speaker.Get(), aCurrent.greeting, aCurrent.greeting != 0))
        {
            m_mirror = false;
            return false;
        }
    }
    auto* manager = MenuTopicManager::Get();
    if (!manager || !DialogueWindow::Show(manager->speaker, speaker.Get()->GetHandle().handle.iBits,
                                            manager->forceGoodbye))
        return false;
    ENGINE_FUNCTION(show, 52853);
    ENGINE_FUNCTION(turn, 40496);
    show(speaker.Get()->GetDisplayFullName());
    turn(PlayerCharacter::Get());
    return true;
}

float Conversations::LookAngle(PlayerCharacter* apPlayer, Engine::SignatureOf<40498>* apReal) const
{
    // 35282 sets menuOpen even when the host skipped the movie. 42338 still limits horizontal input.
    const auto* manager = MenuTopicManager::Get();
    if (!manager || !manager->menuOpen)
        return apReal(apPlayer);
    const auto target = m_target.load();
    if (!target || manager->speaker != target->speaker.handle)
        return apReal(apPlayer);
    const auto input = m_input();
    const auto display = m_display.load();
    if (m_decide.freeLook(input && input->CanAct(), target->cause.conversation,
                          display ? display->turn.conversation : ActionId{}))
        return std::numeric_limits<float>::max();
    return apReal(apPlayer);
}

void Conversations::Display(const DialogueDisplay& aDisplay)
{
    if (aDisplay.turn.conversation == ActionId{})
        m_display.store(nullptr);
    else
        m_display.store(std::make_shared<const DialogueDisplay>(aDisplay));
}

void Conversations::Hide()
{
    const auto display = m_display.exchange(nullptr);
    m_rollover = false;
    if (m_mirror.exchange(false))
        if (auto* manager = MenuTopicManager::Get())
            manager->Clear();
    auto* ui = UI::Get();
    auto* queue = UIMessageQueue::Get();
    if (!queue || !ui)
        return;
    if (!ui->GetMenuOpen(kMenu))
    {
        // Retire a queued show too, even when the movie has not been installed yet.
        if (display)
            queue->AddMessage(kMenu, UIMessage::kForceHide, nullptr);
        return;
    }
    // 51506 needs the fade-out message to restore HUD subtitles.
    auto* data = UIMessageQueue::CreateData();
    if (data)
        data->data.b = true;
    m_closing = true;
    queue->AddMessage(kMenu, UIMessage::kHide, data);
}

bool Conversations::HoldList()
{
    if (s_presenting || (!m_mirror && !m_target.load()))
        return false;
    m_shown = true;
    return true;
}

bool Conversations::HoldReady() const
{
    if (s_presenting)
        return false;
    const auto display = m_display.load();
    return display && display->HoldsProgress();
}

bool Conversations::Closed(MenuTopicManager* apManager, const MenuOpenCloseEvent* apEvent)
{
    if (!apEvent)
        return false;
    if (!apEvent->menuName.Is(kMenu))
    {
        Window(*apEvent);
        return false;
    }
    if (apEvent->opening)
        return false;
    const bool requested = m_closing.exchange(false);
    const bool display = m_display.load() != nullptr;
    const bool target = m_target.load() != nullptr;
    auto step = DialogueWindow::Close(requested, display, target);
    if (step == DialogueClose::Native)
        return false;
    if (step == DialogueClose::CheckWindows)
        step = DialogueWindow::Close(requested, display, target, Windows(false));
    if (step == DialogueClose::Leave)
        Submit(DialogueAction::Leave);
    if (apManager)
        apManager->closeInProgress = false;
    return true;
}

bool Conversations::List(const Conversation& aCurrent, bool aRefill)
{
    auto* manager = MenuTopicManager::Get();
    const auto speaker = Resolve(aCurrent.speaker);
    auto* movie = Movie();
    if (!manager || !speaker.Get() || manager->speaker != speaker.Get()->GetHandle().handle.iBits ||
        !manager->dialogueList || !movie || manager->forceGoodbye || Windows(false))
        return false;
    if (!Replace(*manager, aCurrent))
        return false;
    if (aRefill || ReadNumber(*movie, kState) != kList)
    {
        movie->SetVariable("_root.DialogueMenu_mc.bAllowProgress", Boolean(false), 0);
        ENGINE_FUNCTION(show, 52857);
        const ScopedSet showing(s_presenting, true);
        show(aCurrent.choices);
        Ready();
    }
    return true;
}

void Conversations::Listen()
{
    // No 52857 for Invisible Continue. Even a silent mirror needs its skip key armed.
    Ready();
}

bool Conversations::Answer(std::string_view aText)
{
    auto* movie = Movie();
    if (!movie)
        return false;
    const auto state = ReadNumber(*movie, kState);
    if (state != kList && state != kPicked && state != kGreeting)
        return false;
    GFxValue argument{};
    argument.type = GFxValue::kString;
    if (state != kPicked)
    {
        movie->SetVariable(kState, Number(kPicked), 0);
        if (state == kGreeting)
        {
            movie->SetVariable("_root.DialogueMenu_mc.TopicListHolder._visible", Boolean(true), 0);
            movie->SetVariable("_root.DialogueMenu_mc.TopicListHolder.PanelCopy_mc._visible", Boolean(true), 0);
        }
        argument.value.string = "topicClicked";
        movie->Invoke("_root.DialogueMenu_mc.TopicListHolder.gotoAndPlay", nullptr, &argument, 1);
        if (state == kGreeting)
            movie->Invoke("_root.DialogueMenu_mc.TopicList.InvalidateData", nullptr, nullptr, 0);
    }
    movie->SetVariable("_root.DialogueMenu_mc.TopicListHolder.TextCopy_mc._visible", Boolean(true), 0);
    const std::string text(aText);
    argument.value.string = text.c_str();
    movie->Invoke("_root.DialogueMenu_mc.TopicListHolder.TextCopy_mc.textField.SetText", nullptr, &argument, 1);
    Ready();
    return true;
}

void Conversations::Highlight(uint32_t aRow)
{
    auto* movie = Movie();
    if (!movie)
        return;
    movie->SetVariable(kAnimating, Boolean(true), 0);
    m_rollover = true;
    m_cursor = Cursor();
    const auto index = Number(aRow);
    movie->Invoke("_root.DialogueMenu_mc.TopicList.SetSelectedTopic", nullptr, &index, 1);
    const auto position = ReadNumber(*movie, "_root.DialogueMenu_mc.TopicList.iScrollPosition");
    if (!position)
        return;
    movie->SetVariable("_root.DialogueMenu_mc.TopicList.iSelectedIndex", Number(*position), 0);
    GFxValue restore[]{Number(*position), Boolean(true)};
    movie->Invoke("_root.DialogueMenu_mc.TopicList.RestoreScrollPosition", nullptr, restore, 2);
    movie->Invoke("_root.DialogueMenu_mc.TopicList.UpdateList", nullptr, nullptr, 0);
}

bool Conversations::Submit(DialogueAction aAction, uint32_t aRow)
{
    const auto input = m_input();
    const auto display = m_display.load();
    const auto roster = m_roster.Read();
    const auto step = DialogueWindow::Submit(input != nullptr, input && input->CanAct(), roster != nullptr,
                                             display != nullptr, m_mirror, m_closing);
    if (step != DialoguePress::Vote)
        return step == DialoguePress::Consume;
    const auto topic = aRow < display->topics.size() ? display->topics[aRow] : 0;
    input->Vote({aAction, roster->player, display->speaker, display->turn, aRow, topic});
    return true;
}

bool Conversations::Pick(const FxDelegateArgs* apArgs)
{
    std::optional<double> index;
    if (apArgs && apArgs->menu && apArgs->args && apArgs->numArgs == 1 &&
        (apArgs->args->type & GFxValue::kTypeMask) == GFxValue::kNumber)
        index = apArgs->args->value.number;
    const auto pick = DialogueWindow::Selection(index, m_input() != nullptr);
    if (pick.step == DialoguePress::Vote)
        return Submit(DialogueAction::Pick, pick.row);
    return pick.step == DialoguePress::Consume;
}

bool Conversations::SkipPressed()
{
    return Submit(DialogueAction::Skip);
}
} // namespace Coop::Native
