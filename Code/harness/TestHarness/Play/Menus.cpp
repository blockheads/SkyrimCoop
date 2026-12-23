#include <AI/Movement/PlayerControls.h>
#include <BSGraphics/BSGraphicsRenderer.h>
#include <BSInput/InputEvent.h>
#include <Functions/Core.h>
#include <Interface/CompassFrames.h>
#include <Interface/GFxArray.h>
#include <Interface/GFxMovie.h>
#include <Interface/IMenu.h>
#include <Interface/MenuCursor.h>
#include <Interface/Menus/MapMenu.h>
#include <Interface/UI.h>
#include <Play/Runtime.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/Menus.h>
#include <VersionDb.h>
#include <adapters/Maps/Map.h>
#include <adapters/Saves/Exit.h>
#include <game/Game.h>
#include <cmath>
#include <format>
#include <limits>
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>
#include <windows.h>

namespace TestHarness
{
namespace
{
InputEventSource* GetInputDeviceManager() noexcept;
// Gives the event the user event it maps to in the open menu or gameplay, as the poll does
// (ControlMap::MapUserEvents 68542; the map's P is PlacePlayerMarker), then sends it.
bool MapAndSend(InputEvent& aEvent, BSFixedString& aUserEvent) noexcept
{
    InputEventSource* pInputDeviceManager = GetInputDeviceManager();
    BSInputEnableManager* pControlMap = BSInputEnableManager::Get(); // ControlMap
    if (!pInputDeviceManager || !pControlMap)
        return false;

    aUserEvent.Set(""); // the pooled one, as a device's event: 52220 drops an unmapped Enter or arrow without it
    ENGINE_FUNCTION(s_mapUserEvents, 68542); // ControlMap::MapUserEvents
    s_mapUserEvents.Get()(pControlMap, &aEvent);

    ENGINE_FUNCTION(s_sendEvent, 68655); // BSTEventSource<InputEvent*>::SendEvent
    InputEvent* pChain = &aEvent;
    s_sendEvent.Get()(pInputDeviceManager, &pChain);
    return true;
}

bool SendButton(InputEvent::Device aDevice, uint32_t aIdCode, bool aDown) noexcept
{
    // One event per button for the whole run (sinks may keep a pointer to one).
    static std::unordered_map<uint64_t, ButtonEvent> s_events;
    const VersionDbPtr<void> buttonEventVtable(208708);
    ButtonEvent& event = s_events[(static_cast<uint64_t>(aDevice) << 32) | aIdCode];
    event.header.pVtable = buttonEventVtable.GetPtr();
    event.header.device = aDevice;
    event.header.eventType = InputEvent::kButton;
    event.header.pNext = nullptr;
    event.idCode = aIdCode;
    event.value = aDown ? 1.f : 0.f;
    event.heldDownSecs = aDown ? 0.f : 0.05f;
    return MapAndSend(event.header, event.userEvent);
}
bool SendKey(uint32_t aScanCode, bool aDown) noexcept
{
    return SendButton(InputEvent::kKeyboard, aScanCode, aDown);
}

InputEventSource* GetInputDeviceManager() noexcept
{
    POINTER_SKYRIMSE(InputEventSource*, s_inputDeviceManager, 402776);
    return *s_inputDeviceManager.Get();
}

bool SendChar(uint32_t aCharacter) noexcept
{
    InputEventSource* pInputDeviceManager = GetInputDeviceManager();
    if (!pInputDeviceManager)
        return false;
    static CharEvent s_event{};
    const VersionDbPtr<void> charEventVtable(236705);
    s_event.header.pVtable = charEventVtable.GetPtr();
    s_event.header.device = static_cast<InputEvent::Device>(5); // as CharEvent's constructor (68634)
    s_event.header.eventType = InputEvent::kChar;
    s_event.header.pNext = nullptr;
    s_event.keyCode = aCharacter;

    ENGINE_FUNCTION(s_sendEvent, 68655); // BSTEventSource<InputEvent*>::SendEvent
    InputEvent* pChain = &s_event.header;
    s_sendEvent.Get()(pInputDeviceManager, &pChain);
    return true;
}

bool SendText(const std::string& aText)
{
    // JSON carries UTF-8. Decode the entire name before sending any UTF-16 CharEvents.
    if (aText.empty() || aText.size() > static_cast<size_t>(std::numeric_limits<int>::max()))
        return false;
    const auto bytes = static_cast<int>(aText.size());
    std::wstring units(aText.size(), L'\0');
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, aText.c_str(), bytes, units.data(), bytes);
    if (!count)
        return false;
    units.resize(static_cast<size_t>(count));
    for (const auto unit : units)
        if (!SendChar(static_cast<uint32_t>(unit)))
            return false;
    return true;
}

bool SendMouseButton(uint32_t aButton, bool aDown) noexcept
{
    return SendButton(InputEvent::kMouse, aButton, aDown);
}

bool SendMouseMove(int32_t aDeltaX, int32_t aDeltaY) noexcept
{
    static MouseMoveEvent s_event{};
    const VersionDbPtr<void> mouseMoveEventVtable(236703);
    s_event.header.pVtable = mouseMoveEventVtable.GetPtr();
    s_event.header.device = InputEvent::kMouse;
    s_event.header.eventType = InputEvent::kMouseMove;
    s_event.header.pNext = nullptr;
    s_event.idCode = 0xA;
    s_event.mouseInputX = aDeltaX;
    s_event.mouseInputY = aDeltaY;
    return MapAndSend(s_event.header, s_event.userEvent);
}

} // namespace

using Json = nlohmann::json;
namespace
{
Json CopyValue(const GFxValue& aValue)
{
    switch (aValue.type & GFxValue::kTypeMask)
    {
    case GFxValue::kBoolean:
        return aValue.value.boolean;
    case GFxValue::kNumber:
        return aValue.value.number;
    case GFxValue::kString: {
        const char* text = aValue.value.string;
        if (text && (aValue.type & GFxValue::kManaged))
            text = *reinterpret_cast<const char* const*>(text);
        if (text)
            return std::string(text);
        return nullptr;
    }
    default:
        return nullptr;
    }
}

Json ReadValue(const std::string& aMenu, const std::string& aPath)
{
    const BSFixedString name(aMenu.c_str());
    auto* ui = UI::Get();
    const auto* menu = ui && ui->GetMenuOpen(name) ? ui->FindMenuByName(name) : nullptr;
    GFxValue value{};
    Json result;
    if (menu && menu->uiMovie && menu->uiMovie->GetVariable(&value, aPath.c_str()))
        result = CopyValue(value);
    GFxArray::Release(value);
    return result;
}

// A list's entry texts in one request (path.length, then each path.N.text): reading them one request an
// entry outlasts a check's deadline. Null when the length is unreadable.
Json ReadTexts(const std::string& aMenu, const std::string& aPath)
{
    constexpr double cMost = 1024;
    const auto count = ReadValue(aMenu, aPath + ".length");
    if (!count.is_number())
        return nullptr;
    const double length = count.get<double>();
    // NaN fails every comparison and would pass the range test: finite and whole before narrowing.
    if (!std::isfinite(length) || length < 0 || length > cMost || std::floor(length) != length)
        return nullptr;
    Json texts = Json::array();
    for (int i = 0; i < static_cast<int>(length); ++i)
        texts.push_back(ReadValue(aMenu, std::format("{}.{}.text", aPath, i)));
    return texts;
}

// On demand only. Compare the movie against the installed characters and the actual native waypoint.
Json MapStatus(uint32_t aReference)
{
    auto* ui = UI::Get();
    const auto* map = ui && !ui->closingAllMenus && ui->GetMenuOpen("MapMenu")
                          ? static_cast<MapMenu*>(ui->FindMenuByName("MapMenu"))
                          : nullptr;
    const auto ports = Coop::Runtime::Ports();
    Json result{{"ok", true}, {"map_ready", map && map->controlsReady}, {"local_map", map && map->localMapShown},
                {"local_map_ready", map && map->localMapControlsReady}, {"players", Json::array()}};
    const auto display = static_cast<const Coop::Native::Map*>(ports.maps)->Display();
    result["compass_start"] = display.slots.start;
    result["compass_count"] = display.slots.count;
    result["map_failures"] = display.mapFailures;
    result["compass_failures"] = display.hudFailures;
    POINTER_SKYRIMSE(CompassFrames, frames, 406118);
    if (frames.Get())
        result["compass_frame"] = frames->player;
    if (const auto here = ports.movement->ReadPlayerPlace())
        result["cell"] = static_cast<uint64_t>(here->cell);
    if (!map && !Coop::Runtime::Ready())
        return result;
    if (const auto pin = ports.maps->Pin())
        result["pin"] = {{"world", pin->world}, {"position", {pin->x, pin->y, pin->z}}};
    if (aReference)
        if (const auto place = ports.maps->ReadMarker(aReference))
            result["place"] = {{"visible", place->visible}, {"fast_travel", place->fastTravel}};
    if (const auto view = Coop::LocalPlay::ActorStatus())
        for (const auto& [id, row] : view->actors)
            if (row.record.player && row.record.owner != view->here && row.binding && row.binding->model)
                result["players"].push_back({{"id", static_cast<uint32_t>(row.record.owner)},
                                             {"name", row.record.actor.looks.name}});
    return result;
}

Json Sent(bool aSent)
{
    if (aSent)
        return {{"ok", true}};
    return {{"ok", false}, {"error", "Input unavailable"}};
}
} // namespace

Json OpenMenus()
{
    Json names = Json::array();
    if (auto* ui = UI::Get(); ui && !ui->closingAllMenus && ui->menuStack.data)
        for (auto* menu : ui->menuStack)
            if (const auto* name = ui->LookupMenuNameByInstance(menu); name && name->AsAscii())
                names.emplace_back(name->AsAscii());
    return names;
}

float LayoutScale()
{
    const auto* window = BSGraphics::GetMainWindow();
    return window && window->uiWindowWidth > 0 ? 1280.f / static_cast<float>(window->uiWindowWidth) : 1.f;
}

Json Cursor()
{
    if (const auto* cursor = MenuCursor::Get())
        return Json::array({cursor->cursorPosX * LayoutScale(), cursor->cursorPosY * LayoutScale()});
    return nullptr;
}

std::optional<Json> MenuCommand(std::string_view aName, const Json& aRequest)
{
    if (aName == "key")
        return Sent(SendKey(aRequest.value("scan", 0u), aRequest.value("down", true)));
    if (aName == "mouse")
    {
        if (aRequest.contains("button"))
            return Sent(SendMouseButton(aRequest.value("button", 0u), aRequest.value("down", true)));
        return Sent(SendMouseMove(aRequest.value("dx", 0), aRequest.value("dy", 0)));
    }
    if (aName == "char")
        return Sent(SendText(aRequest.value("text", "")));
    if (aName == "map_status")
        return MapStatus(aRequest.value("reference", 0u));
    if (aName == "clear_map_marker")
        return Sent(Coop::Runtime::Ready() && Coop::Runtime::Ports().maps->SetPin({}));
    if (aName == "menu_var")
        return Json{{"ok", true}, {"value", ReadValue(aRequest.value("menu", ""), aRequest.value("path", ""))}};
    if (aName == "menu_texts")
        return Json{{"ok", true}, {"value", ReadTexts(aRequest.value("menu", ""), aRequest.value("path", ""))}};
    if (aName == "main_menu")
        return Sent(Coop::Native::RequestMainMenu());
    return std::nullopt;
}
} // namespace TestHarness
