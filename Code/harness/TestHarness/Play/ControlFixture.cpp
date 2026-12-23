#include <AI/Movement/PlayerControls.h>
#include <BSGraphics/BSGraphicsRenderer.h>
#include <Magic/ActorMagicCaster.h>
#include <Play/Runtime.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <RmlUi/Core.h>
#include <TestHarness/Play/Actions.h>
#include <TestHarness/Play/ControlFixture.h>
#include <TestHarness/Play/SessionProbe.h>
#include <TestHarness/Play/ControlStage.h>
#include <TestHarness/Play/Menus.h>
#include <TestHarness/Play/PlayerInput.h>
#include <TestHarness/Play/Scheduled.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cwchar>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <windows.h>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;
Controls::Actions s_action;
Controls::Scheduled s_scheduled;

double NowMs()
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

using Controls::Failure;

Json InputState()
{
    const auto* map = BSInputEnableManager::Get();
    if (!map)
        return Failure("the input system is not up");
    auto contexts = Json::array();
    for (uint32_t i = 0; i < map->contextStack.length; ++i)
        contexts.push_back(map->contextStack[i]);
    return {{"ok", true},
            {"contexts", std::move(contexts)},
            {"controls", map->enabledControls},
            {"text_entry", map->textEntryCount},
            {"ignore_keyboard_mouse", map->ignoreKeyboardMouse}};
}

struct Element
{
    std::string text;
    std::array<float, 4> box;
};

using Elements = std::map<std::string, Element>;
std::atomic<std::shared_ptr<const Elements>> s_elements;
std::atomic<bool> s_listening{};

void ReadVisible(Rml::Element& aElement, Elements& aOut)
{
    if (!aElement.IsVisible())
        return;
    if (const auto& id = aElement.GetId(); !id.empty())
    {
        const auto at = aElement.GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto size = aElement.GetBox().GetSize(Rml::BoxArea::Border);
        aOut.try_emplace(id, Element{aElement.GetInnerRML(), {at.x, at.y, size.x, size.y}});
    }
    for (int i = 0; i < aElement.GetNumChildren(); ++i)
        ReadVisible(*aElement.GetChild(i), aOut);
}

Json UiElement(const std::string& aId)
{
    const auto shown = s_elements.load();
    if (!shown)
        return Failure("the UI is not up");
    if (const auto it = shown->find(aId); it != shown->end())
    {
        auto box = it->second.box;
        for (auto& side : box)
            side *= LayoutScale();
        return {{"ok", true}, {"shown", true}, {"text", it->second.text}, {"box", box}};
    }
    return {{"ok", true}, {"shown", false}};
}

std::optional<std::string> ClipboardText(HANDLE aData)
{
    const auto count = GlobalSize(aData) / sizeof(wchar_t);
    const auto* data = static_cast<const wchar_t*>(GlobalLock(aData));
    if (!data)
        return {};
    const auto length = wcsnlen(data, count);
    std::optional<std::string> result;
    if (!length && count)
        result.emplace();
    else if (length < count && length <= static_cast<size_t>(std::numeric_limits<int>::max()))
    {
        const int units = static_cast<int>(length);
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, data, units, nullptr, 0, nullptr, nullptr);
        if (bytes > 0)
        {
            std::string text(static_cast<size_t>(bytes), '\0');
            if (WideCharToMultiByte(CP_UTF8, 0, data, units, text.data(), bytes, nullptr, nullptr) == bytes)
                result = std::move(text);
        }
    }
    GlobalUnlock(aData);
    return result;
}

Json Clipboard()
{
    if (!OpenClipboard(nullptr))
        return Failure("clipboard unavailable");
    const HANDLE data = GetClipboardData(CF_UNICODETEXT);
    const auto text = data ? ClipboardText(data) : std::nullopt;
    CloseClipboard();
    if (!text)
        return Failure("clipboard has no readable text");
    return {{"ok", true}, {"text", *text}};
}

Json Interrupt(const Json& aRequest)
{
    auto* actor = Cast<Actor>(TESForm::GetById(aRequest.value("caster", 0x14u)));
    const auto source = aRequest.value("source", 1u);
    if (!actor || source >= std::size(actor->casters) || !actor->casters[source])
        return Failure("no such magic caster");
    actor->casters[source]->InterruptCast();
    return {{"ok", true}};
}

Json Input(const Json& aRequest)
{
    const auto button = Controls::ButtonByName(aRequest.value("button", ""));
    if (!button)
        return Failure("unknown button");
    if (s_action.HoldsButton(*button))
        return Failure("button held by the running action");
    const auto held = Controls::Set(*button, aRequest.value("down", true));
    if (!held)
        return Failure("the input system is not up");
    return {{"ok", true}, {"held", *held}};
}

// A scheduled delivery runs outside the RPC's JSON error boundary. Check every field before queueing.
bool ValidInput(std::string_view aCommand, const Json& aRequest)
{
    const auto number = [&](const char* key) { return !aRequest.contains(key) || aRequest[key].is_number_integer(); };
    if (aRequest.contains("down") && !aRequest["down"].is_boolean())
        return false;
    if (aCommand == "input")
        return aRequest.contains("button") && aRequest["button"].is_string();
    if (aCommand == "char")
        return aRequest.contains("text") && aRequest["text"].is_string();
    if (aCommand == "key")
        return aRequest.contains("scan") && number("scan");
    return number("button") && number("dx") && number("dy");
}

Json Deliver(std::string_view aCommand, const Json& aRequest)
{
    if (aCommand == "input")
        return Coop::Runtime::Ready() ? Input(aRequest) : Failure("not in the world yet");
    if (auto sent = MenuCommand(aCommand, aRequest))
        return std::move(*sent);
    return Failure("no such device command");
}
} // namespace

void ObserveControlUi(Rml::Context& aContext)
{
    ObserveSessionUi(aContext);
    if (!s_listening.load())
        return;

    // The picker needs a one-shot read on its first visible frame. Inspect only the join subtree,
    // reached from the top-level backdrop in join.rml. No DOM pointers cross the draw boundary.
    for (int i = 0; i < aContext.GetNumDocuments(); ++i)
    {
        auto* document = aContext.GetDocument(i);
        if (!document)
            continue;
        for (int j = 0; j < document->GetNumChildren(); ++j)
        {
            auto* root = document->GetChild(j);
            if (root->GetId() != "join-backdrop" || !root->IsVisible(true))
                continue;
            auto shown = std::make_shared<Elements>();
            ReadVisible(*root, *shown);
            s_elements.store(std::move(shown));
            return;
        }
    }

    static const auto empty = std::make_shared<const Elements>();
    if (s_elements.load() != empty)
        s_elements.store(empty);
}

std::optional<Json> ControlFixture(std::string_view aCommand, const Json& aRequest)
{
    if (aCommand == "clock")
        return s_scheduled.Clock(NowMs());
    if (aCommand == "scheduled")
        return s_scheduled.Take(aRequest.value("id", uint64_t{}));
    if (aCommand == "input" || aCommand == "key" || aCommand == "mouse" || aCommand == "char")
    {
        if (!ValidInput(aCommand, aRequest))
            return Failure("invalid input fields");
        if (aRequest.contains("at"))
            return s_scheduled.Queue(aCommand, aRequest, Coop::Runtime::Ready());
        return Deliver(aCommand, aRequest);
    }
    if (aCommand == "input_state")
        return InputState();
    if (aCommand == "ui_element")
        return UiElement(aRequest.value("id", ""));
    if (aCommand == "clipboard")
        return Clipboard();
    if (aCommand == "close_window")
    {
        const auto* window = BSGraphics::GetMainWindow();
        if (!window || !window->hWnd || !PostMessageW(window->hWnd, WM_CLOSE, 0, 0))
            return Failure("no game window");
        return Json{{"ok", true}};
    }
    if (aCommand == "last_swing")
        return Controls::LastSwing();
    if (aCommand == "act_cancel")
        s_action.Cancel();
    if (aCommand == "act_state" || aCommand == "act_cancel")
        return s_action.State();

    if (aCommand != "act" && aCommand != "interrupt")
    {
        if (auto result = Controls::StageView(aCommand, aRequest))
            return result;
        return Controls::StageActor(aCommand, aRequest);
    }
    if (!Coop::Runtime::Ready())
        return Failure("not in the world yet");
    if (aCommand == "interrupt")
        return Interrupt(aRequest);
    return s_action.Start(aRequest);
}

void PollControls()
{
    if (!s_listening.exchange(true))
        Controls::WatchDevices(true);
    const bool ready = Coop::Runtime::Ready();
    Controls::WatchSwings(ready);
    if (ready)
    {
        Controls::PollButtons();
        s_action.Poll();
    }
    else
    {
        s_action.Cancel();
        Controls::ReleaseButtons();
    }
    s_scheduled.Poll(NowMs(), ready, Deliver);
}

void StopControls()
{
    s_listening.store(false);
    Controls::WatchDevices(false);
    s_scheduled = {};
    Controls::WatchSwings(false);
    s_action.Cancel();
    Controls::ReleaseButtons();
    s_elements.store(nullptr);
}
} // namespace TestHarness
