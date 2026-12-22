#include <AI/AIProcess.h>
#include <AI/Movement/PlayerControls.h>
#include <BSCore/BSSpinLock.h>
#include <BSInput/ActivateHandler.h>
#include <BSInput/InputEvent.h>
#include <Camera/PlayerCamera.h>
#include <Camera/VATS.h>
#include <Functions/Core.h>
#include <Havok/bhkCharacterController.h>
#include <Havok/bhkCollision.h>
#include <Hooks/Initializer.h>
#include <Intercepts/Observers.h>
#include <Intercepts/Ui.h>
#include <Misc/MiddleProcess.h>
#include <NetImmerse/NiCamera.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TestHarness/Play/ControlFixture.h>
#include <TestHarness/Play/Menus.h>
#include <TestHarness/Play/PlayerInput.h>
#include <Utils.h>
#include <VersionDb.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <glm/glm.hpp>
#include <spdlog/spdlog.h>

namespace TestHarness
{
namespace
{
struct Mapping
{
    std::string_view name;
    InputEvent::Device device;
    uint32_t scan;
};

// Default DirectInput bindings. The left mouse button controls the right hand.
constexpr Mapping kBindings[] = {{"right", InputEvent::kMouse, 0},
                                 {"left", InputEvent::kMouse, 1},
                                 {"ready", InputEvent::kKeyboard, 0x13},
                                 {"sneak", InputEvent::kKeyboard, 0x1D},
                                 {"forward", InputEvent::kKeyboard, 0x11},
                                 {"shout", InputEvent::kKeyboard, 0x2C},
                                 {"activate", InputEvent::kKeyboard, 0x12},
                                 {"back", InputEvent::kKeyboard, 0x1F},
                                 {"strafe_left", InputEvent::kKeyboard, 0x1E},
                                 {"strafe_right", InputEvent::kKeyboard, 0x20}};
static_assert(std::size(kBindings) == static_cast<size_t>(Controls::Button::Count));

using Clock = std::chrono::steady_clock;
struct Key
{
    ButtonEvent event; // A sink may retain the address.
    std::optional<Clock::time_point> pressed;
};

Key s_keys[std::size(kBindings)];
uint32_t s_animations{};
bool s_equipping{}, s_unequipping{};

// Device polling may run on the loading thread. Read just this chain, never a menu or a sink.
void InputSent(const InputEvent* apEvent, bool aReleasesOnly)
{
    for (auto* event = apEvent; event; event = event->pNext)
    {
        if (event->eventType != InputEvent::kButton ||
            (event->device != InputEvent::kKeyboard && event->device != InputEvent::kMouse))
            continue;
        const auto* button = reinterpret_cast<const ButtonEvent*>(event);
        if (!button->IsPress() && !button->IsRelease())
            continue;
        const bool taken = aReleasesOnly && !button->IsRelease();
        const auto* name = button->userEvent.AsAscii();
        spdlog::info("Input: {} 0x{:X} '{}' {} to {}", event->device == InputEvent::kMouse ? "mouse" : "keyboard",
                     button->idCode, name ? name : "", button->IsPress() ? "press" : "release", taken ? "UI" : "game");
    }
}

bool DevicePolling()
{
    const auto* flag = std::getenv("SKYRIMCOOP_IGNORE_DEVICES");
    return !flag || !*flag || std::string_view(flag) == "0";
}

// ConnectHooks has registered the UI, and no hook can run until commit. Keep
// every callback including the UI's own input policy when using real devices.
bool (*s_pollDevices)(){};
std::atomic_bool s_ignoreDevices{};
bool PollDevices()
{
    if (s_ignoreDevices.load())
        return false;
    return !s_pollDevices || s_pollDevices();
}

Hooks::Initializer s_devices([] {
    auto ui = Hooks::SetUiCallbacks({});
    s_pollDevices = ui.pollDevices;
    ui.pollDevices = &PollDevices;
    Hooks::SetUiCallbacks(ui);
});

bool GraphFlag(Actor& aActor, const char* apName)
{
    BSFixedString name(apName);
    bool value{};
    const bool found = EngineVirtual(aActor.animationGraphHolder).GetVariableBool(&name, &value);
    name.Release();
    return found && value;
}
} // namespace

bool KillCamera()
{
    const auto* vats = VATS::Get();
    return vats && vats->mode == VATS::kKillCam;
}

void ReadControls(nlohmann::json& aPlayer)
{
    aPlayer["equipping"] = s_equipping;
    aPlayer["unequipping"] = s_unequipping;
    aPlayer["equip_animations"] = s_animations;
    aPlayer["grabbed"] = Controls::Grabbed();
    aPlayer["character_state"] = Controls::CharacterState();
    // 42420's press state: a hold is tried once per press, and both clear on the key-up it sees.
    const auto* controls = PlayerControls::GetInstance();
    if (const auto* activate = controls ? controls->pActivateHandler : nullptr)
        aPlayer["activate"] = {{"pending", activate->pending}, {"attempted", activate->attempted}};
}

namespace Controls
{
std::optional<Button> ButtonByName(std::string_view aName)
{
    const auto it = std::ranges::find(kBindings, aName, &Mapping::name);
    if (it == std::end(kBindings))
        return {};
    return static_cast<Button>(it - std::begin(kBindings));
}

bool Down(Button aButton)
{
    return s_keys[static_cast<size_t>(aButton)].pressed.has_value();
}

std::optional<float> Set(Button aButton, bool aDown)
{
    POINTER_SKYRIMSE(InputEventSource*, source, 402776);
    auto* manager = source.Get() ? *source.Get() : nullptr;
    auto* controls = BSInputEnableManager::Get();
    const VersionDbPtr<void> table(208708);
    const auto index = static_cast<size_t>(aButton);
    const auto& mapping = kBindings[index];
    auto& key = s_keys[index];
    if (!manager || !controls || !table.GetPtr())
    {
        if (!aDown)
            key.pressed.reset();
        return {};
    }
    auto& event = key.event;
    event.header = {table.GetPtr(), mapping.device, InputEvent::kButton, nullptr};
    event.idCode = mapping.scan;
    const auto now = Clock::now();
    const float held = key.pressed ? std::chrono::duration<float>(now - *key.pressed).count() : 0.f;
    event.value = aDown ? 1.f : 0.f;
    event.heldDownSecs = !aDown ? std::max(held, 0.01f) : key.pressed ? std::max(held, 0.001f) : 0.f;

    // Resolve the press through the control map. Keep its interned event through the matching release.
    if (!key.pressed)
    {
        if (event.userEvent.data)
            event.userEvent.Release();
        ENGINE_FUNCTION(map, 68542);
        map(controls, &event.header);
    }
    if (!aDown)
        key.pressed.reset();
    else if (!key.pressed)
        key.pressed = now;

    ENGINE_FUNCTION(send, 68655);
    InputEvent* chain = &event.header;
    send(manager, &chain);
    return held;
}

bool MoveMouse(int32_t aX, int32_t aY)
{
    const auto result = MenuCommand("mouse", {{"dx", aX}, {"dy", aY}});
    return result && result->value("ok", false);
}

void WatchDevices(bool aActive)
{
    // Manual input on the Windows duo is opt-in. Injected commands go straight to SendEvent.
    static const bool enabled = DevicePolling();
    s_ignoreDevices.store(aActive && !enabled);
    Hooks::g_inputObserver.store(aActive ? &InputSent : nullptr);
}

void PollButtons()
{
    // A melee press needs a held event on subsequent frames.
    for (size_t i = 0; i < std::size(s_keys); ++i)
        if (s_keys[i].pressed)
            (void)Set(static_cast<Button>(i), true);

    // A draw may begin and end between two status reads.
    auto* player = PlayerCharacter::Get();
    if (player && (player->IsStillLoading() || !player->GetNiNode()))
        player = nullptr;
    const bool busy = s_equipping || s_unequipping;
    s_equipping = player && GraphFlag(*player, "IsEquipping");
    s_unequipping = player && GraphFlag(*player, "IsUnequipping");
    if (!busy && (s_equipping || s_unequipping))
        ++s_animations;
}

void ReleaseButtons()
{
    for (size_t i = 0; i < std::size(s_keys); ++i)
    {
        auto& key = s_keys[i];
        if (key.pressed)
            (void)Set(static_cast<Button>(i), false);
        key.pressed.reset();
        if (key.event.userEvent.data)
            key.event.userEvent.Release();
    }
    s_equipping = s_unequipping = false;
}

bool TakesInput()
{
    // LoadWaitSpinner can stay listed after a coc while gameplay already accepts keys.
    for (const auto& menu : OpenMenus())
        if (menu != "HUD Menu" && menu != "LoadWaitSpinner")
            return false;
    return !KillCamera();
}

int32_t CharacterState()
{
    const auto* player = PlayerCharacter::Get();
    const auto* process = player ? player->currentProcess : nullptr;
    const auto* middle = process ? process->middleProcess : nullptr;
    return middle && middle->charController ? middle->charController->state : -1;
}

uint32_t Grabbed()
{
    const auto* player = PlayerCharacter::Get();
    return player && player->grabbedObject ? TESObjectREFR::FormIdByHandle(player->grabbedObject) : 0;
}

bool ActorTarget(uint32_t aForm)
{
    return aForm && Cast<Actor>(TESForm::GetById(aForm));
}

std::optional<Position> ReferencePlace(uint32_t aForm)
{
    auto* ref = Cast<TESObjectREFR>(TESForm::GetById(aForm));
    if (!ref || ref->IsDeleted())
        return {};
    // A held object's reference can lag its first moving body.
    if (!Cast<Actor>(ref))
        if (auto* node = ref->GetNiNode())
            for (const auto* collision : CollisionObjectsOf(*node))
            {
                const auto* body = collision && collision->body ? collision->body->referencedObject : nullptr;
                auto* world = body ? WorldOf(*body) : nullptr;
                if (!world)
                    continue;
                const BSReadLockGuard lock(world->worldLock);
                if (body->IsDynamic())
                {
                    const auto* p = body->translation;
                    return Position{p[0] * cHavokToGame, p[1] * cHavokToGame, p[2] * cHavokToGame};
                }
            }
    return Position{ref->position.x, ref->position.y, ref->position.z};
}

std::optional<std::array<float, 2>> PlayerAngles()
{
    const auto* player = PlayerCharacter::Get();
    if (!player)
        return {};
    // Mounted Forward follows the camera. Its local X axis points down the sight line.
    const auto* camera = PlayerCamera::Get();
    if (camera && camera->state && camera->state->id == TESCameraState::kMount)
    {
        const auto* root = NiCamera::WorldRoot();
        if (!root)
            return {};
        const auto& r = root->world.rotate;
        return std::array{glm::degrees(std::atan2(r[0][0], r[1][0])),
                          glm::degrees(std::atan2(-r[2][0], std::hypot(r[0][0], r[1][0])))};
    }
    return std::array{glm::degrees(player->rotation.z), glm::degrees(player->rotation.x)};
}
} // namespace Controls
} // namespace TestHarness
