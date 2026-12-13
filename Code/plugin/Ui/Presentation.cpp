#include <Intercepts/Ui.h>
#include <NoCopyMove.h>
#include <Play/SaveGate.h>
#include <PluginOwner.h>
#include <Ui/Presentation.h>
#include <Ui/UiService.h>
#include <adapters/Interface/Presentation.h>
#include <algorithm>
#include <atomic>
#include <join/rules/JoinPanel.h>
#include <memory>
#include <ui_models/HudVisibility.h>
#include <utility>
#include <windows.h>

namespace Coop::Presentation
{
namespace
{
namespace Adapter = Native::Presentation;

struct Pipeline
{
    void Attach(Adapter::Window aWindow) noexcept
    {
        window = aWindow.handle;
        ui.Attach(aWindow.chain);
    }

    UiService ui;
    std::atomic<HWND> window;
    std::atomic_flag drawing;
};

PluginOwner<Pipeline> s_pipeline;
std::atomic<bool> s_enabled{};
std::atomic_uint s_inFlight{};

// Count first, then check publication. Shutdown closes admission before checking this
// count. Keep both operations sequentially consistent so neither can miss the other.
struct Callback
{
    Callback() noexcept
    {
        ++s_inFlight;
    }
    ~Callback() noexcept
    {
        --s_inFlight;
    }
    NO_COPY_MOVE(Callback);
};

bool RequestClose(HWND aWindow)
{
    const Callback callback;
    return s_enabled && Adapter::RequestClose(s_pipeline->window.load(), aWindow);
}

void Prepare(BSGraphics::RendererInitOSData& aOS)
{
    if (const Callback callback; s_enabled)
        Adapter::Prepare(aOS);
}

void Created(const BSGraphics::Renderer& aRenderer)
{
    if (const Callback callback; s_enabled)
        s_pipeline->Attach(Adapter::Created(aRenderer));
}

bool PollDevices()
{
    const Callback callback;
    return !s_enabled || Adapter::PollDevices(s_pipeline->window.load());
}

void Draw(bool aBeforeCursor)
{
    const Callback callback;
    if (!s_enabled)
        return;
    auto& pipeline = *s_pipeline;
    // The loading loop can also draw. Never wait inside Skyrim's render lock or
    // re-enter RmlUi while the immediate context is bound to the overlay.
    if (pipeline.drawing.test_and_set(std::memory_order_acquire))
        return;
    // A loading frame must never consume the main loop's cursor draw.
    static thread_local bool s_underCursor{};
    if (aBeforeCursor || !s_underCursor)
        pipeline.ui.Render();
    s_underCursor = aBeforeCursor;
    pipeline.drawing.clear(std::memory_order_release);
}

Hooks::InputRoute TakeInput(const InputEvent* apChain)
{
    using enum Hooks::InputRoute;
    const Callback callback;
    if (!s_enabled)
        return Forward;
    std::vector<Ui::Button> buttons;
    using Device = Ui::Button::Device;
    while (const auto cButton = Adapter::NextButton(apChain))
        buttons.push_back(
            {cButton->mouse ? Device::Mouse : Device::Keyboard, cButton->code, cButton->press, cButton->release});
    const auto input = s_pipeline->ui.TakeInput(buttons);
    // A pick commits after publication. Read the same live boundary as save requests.
    if (input.guardGuest && Runtime::Access()->mode == SaveMode::Guest)
        return Releases;
    return input.taken ? Overlay : Forward;
}
} // namespace

void Initialize() noexcept
{
    if (s_pipeline)
        return;
    s_pipeline = MakePluginOwner<Pipeline>();
    // Hot reload misses renderer creation. Keep RmlUi initialization on the first draw.
    s_pipeline->Attach(Adapter::ExistingWindow());
    Hooks::SetUiCallbacks({.requestClose = &RequestClose,
                           .prepare = &Prepare,
                           .created = &Created,
                           .cursorDisplay = [] { Draw(true); },
                           .render = [] { Draw(false); },
                           .pollDevices = &PollDevices,
                           .takeInput = &TakeInput});
    s_enabled = true;
}

std::vector<Ui::Intent> Update(const JoinPanel& acPanel, Ui::Content aContent)
{
    const Callback callback;
    if (!s_enabled)
        return {};

    Ui::Snapshot view;
    view.content = std::move(aContent);
    const auto cRevision = acPanel.revision;
    view.revision = cRevision;
    view.join = {.visible = acPanel.visible,
                 .state = std::string(JoinStateName(acPanel.state)),
                 .progress = acPanel.progress,
                 .reason = std::string(JoinReasonName(acPanel.reason)),
                 .message = acPanel.message,
                 .details = acPanel.details,
                 .back = acPanel.back == JoinAction::Dismiss,
                 .nativeMenu = acPanel.readingItems};
    view.join.choices.reserve(acPanel.choices.size());
    for (const auto& cRow : acPanel.choices)
        view.join.choices.push_back({cRow.name, cRow.source});

    const auto cMenus = Adapter::ReadMenus(view.join.Buttons());
    const auto controls = DecideJoinControls(acPanel, cMenus.blockingMenu);
    view.guardGuest = controls.guardGuest;
    view.join.cancelWait = controls.cancelWait;
    if (view.join.cancelWait)
        view.join.message += " Press Esc to cancel.";
    // A guest waiting for the wipe load can still be in the main menu.
    view.onlyHudOpen = cMenus.onlyHudOpen || view.content.death.waiting;
    const Ui::HudVisibility cHud{cMenus.menuSystemVisible, cMenus.hudOpen,     cMenus.movieReady,
                                 cMenus.blockingMenu,      cMenus.rootVisible, cMenus.hudClipVisible,
                                 cMenus.healthClipVisible};
    view.hudVisible = cHud.AllowsParty();
    if (cMenus.cursor)
        view.cursor = Ui::Cursor{cMenus.cursor->x, cMenus.cursor->y};
    if (cMenus.blockingMenu && !view.content.death.waiting)
        view.content.death = {};

    auto& ui = s_pipeline->ui;
    ui.Publish(std::move(view));
    auto intents = ui.Drain();
    std::erase_if(intents,
                  [cRevision](const Ui::Intent& acIntent) { return Ui::StalePanelInput(acIntent, cRevision); });
    return intents;
}

bool Shutdown() noexcept
{
    s_enabled = false;
    if (s_inFlight != 0)
    {
        // A reload can time out. Leave the overlay usable until a frame can retire it.
        s_enabled = true;
        return false;
    }
    s_pipeline.reset();
    return true;
}
} // namespace Coop::Presentation
