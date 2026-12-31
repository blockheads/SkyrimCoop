#include <AI/AIProcess.h>
#include <AI/Movement/PlayerControls.h>
#include <Camera/PlayerCamera.h>
#include <Forms/TESIdleForm.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESPackage.h>
#include <Functions/AI.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Papyrus.h>
#include <Functions/Screen.h>
#include <Interface/IMenu.h>
#include <Interface/UI.h>
#include <Misc/GameVM.h>
#include <RTTI.h>
#include <TES.h>
#include <VersionDb.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Scenes/PlayerScreen.h>
#include <bit>
#include <cmath>

namespace Coop::Native
{
namespace
{
bool Toggle(uint32_t aFlags, bool aEnable)
{
    auto* map = BSInputEnableManager::Get();
    if (!map || !PlayerControls::GetInstance())
        return false;
    ENGINE_FUNCTION(enable, 55455);
    ENGINE_FUNCTION(disable, 55454);
    ENGINE_FUNCTION(toggle, 68545);
    const auto call = aEnable ? enable.Get() : disable.Get();
    const auto movement = aFlags & Control::move;
    // The script toggle couples movement and jump. Restore a partial ControlMap lock exactly.
    if (movement && movement != Control::move)
        toggle(map, movement, aEnable, true);
    const bool script = (aFlags & Control::scriptPov) != 0;
    const bool beast = (aFlags & Control::beastPov) != 0;
    call(nullptr, 0, nullptr, movement == Control::move, aFlags & Control::fight, script || beast,
         aFlags & Control::look, aFlags & Control::sneak, aFlags & Control::menus, aFlags & Control::activate,
         aFlags & Control::journal, script ? 0 : 1);
    if (script && beast)
        call(nullptr, 0, nullptr, false, false, true, false, false, false, false, false, 1);
    return true;
}

TESForm* ResolveForm(uint32_t aId, FormType aType)
{
    auto* form = aId ? TESForm::GetById(aId) : nullptr;
    return form && form->formType == aType && !form->IsDeleted() ? form : nullptr;
}

const float* ImageClock()
{
    POINTER_SKYRIMSE(float, clock, 400912);
    return clock.Get();
}

ImageSpaceModifierInstanceForm* AppliedImage(ImageSpaceModifierInstance& aInstance)
{
    auto* form = aInstance.AsForm();
    if (!form || !form->pImod || (form->flags & ImageSpaceModifierInstanceForm::kCrossFade))
        return nullptr;
    return form;
}

ImageSpaceModifierInstanceForm* LatestImage(uint32_t aForm)
{
    auto* world = TES::Get();
    if (!world)
        return nullptr;
    // Apply appends. Holds of the same form share its latest age. Blend owns its own pair.
    ImageSpaceModifierInstanceForm* latest{};
    for (auto* instance : world->activeImageSpaceModifiers)
        if (auto* image = AppliedImage(*instance); image && image->pImod->formID == aForm)
            latest = image;
    return latest;
}

bool ApplyImage(TESImageSpaceModifier& aImage, const ScreenEffect& aEffect)
{
    if (aEffect.resume && *aEffect.resume > 0 && !aImage.animated)
        return false;
    std::optional<float> start;
    if (aEffect.resume && aImage.animated)
    {
        const auto* now = ImageClock();
        if (!now || *aEffect.resume > aImage.duration)
            return false;
        start = *now - *aEffect.resume;
        if (!std::isfinite(*start) || *start <= ImageSpaceModifierInstanceForm::kNotStarted)
            return false;
    }

    // 35657 restored the old strength. The host can reapply the same form during transfer.
    if (auto* saved = aEffect.resume ? LatestImage(aImage.formID) : nullptr)
    {
        saved->strength = aEffect.strength;
        if (start)
            saved->started = *start;
        return true;
    }
    ENGINE_FUNCTION(apply, 55936);
    auto* instance = apply(nullptr, 0, &aImage, aEffect.strength);
    if (!instance)
        return false;
    if (start && instance == LatestImage(aImage.formID))
        instance->started = *start;
    return true;
}

bool PlayImage(const ScreenEffect& aEffect)
{
    auto* image = ResolveForm(aEffect.form, FormType::ImageAdapter);
    if (!image)
        return false;
    if (!aEffect.release)
        return ApplyImage(*static_cast<TESImageSpaceModifier*>(image), aEffect);
    ENGINE_FUNCTION(remove, 55939);
    remove(nullptr, 0, image);
    return true;
}

bool BlendImage(const ScreenEffect& aEffect)
{
    if (aEffect.release)
    {
        ENGINE_FUNCTION(stop, 55949);
        stop(nullptr, 0, nullptr, aEffect.duration);
        return true;
    }
    auto* image = ResolveForm(aEffect.form, FormType::ImageAdapter);
    if (!image)
        return false;
    ENGINE_FUNCTION(blend, 55937);
    blend(nullptr, 0, image, aEffect.duration);
    return true;
}

bool PlayIdle(uint32_t aForm)
{
    auto* vm = SkyrimVM::Get();
    auto* player = PlayerCharacter::Get();
    auto* idle = Cast<TESIdleForm>(TESForm::GetById(aForm));
    if (!vm || !vm->virtualMachine || !player || !player->currentProcess || !idle || idle->IsDeleted())
        return false;
    ENGINE_FUNCTION(play, 54732);
    return play(vm->virtualMachine, 0, player, idle);
}

bool PlayAnimation(const std::string& aName)
{
    auto* player = PlayerCharacter::Get();
    if (!player || !player->GetNiNode())
        return false;
    BSFixedString name(aName.c_str());
    const bool played = player->SendAnimationEvent(&name);
    name.Release();
    return played;
}

bool SetPerspective(bool aFirst)
{
    auto* camera = PlayerCamera::Get();
    if (!camera)
        return false;
    if (aFirst)
        camera->ForceFirstPerson();
    else
        camera->ForceThirdPerson();
    return true;
}

bool SetDriven(bool aDriven)
{
    auto* player = PlayerCharacter::Get();
    if (!player || !player->movementDrivenControl || !player->currentProcess)
        return false;
    player->SetAIDriven(aDriven);
    return true;
}

MenuInput ReadMenuInput(UI& aUi)
{
    // 82082 and 82083 own menuStack under this lock. Release it before touching the player.
    const auto lock = aUi.TryMenus();
    if (!lock || aUi.closingAllMenus || (aUi.menuStack.length && !aUi.menuStack.data))
        return MenuInput::Unavailable;
    if (!aUi.menuStack.length)
        return MenuInput::Free;
    // Co-op removes the pause flags. A gamepad can also clear UsesCursor on a still-interactive menu.
    constexpr uint32_t input = IMenu::kUsesMenuContext | IMenu::kModal | IMenu::kApplicationMenu |
                               IMenu::kInventoryItemMenu | IMenu::kUsesCursor | IMenu::kUpdateUsesCursor |
                               IMenu::kPausesGame;
    for (const auto* menu : aUi.menuStack)
        if (menu && !(menu->uiMenuFlags & IMenu::kAlwaysOpen) && (menu->uiMenuFlags & input))
            return MenuInput::Taken;
    return MenuInput::Free;
}

PackageSlot Running(const AIProcess& aProcess)
{
    const auto& slot = aProcess.currentPackage;
    return {slot.package ? slot.package->formID : 0, reinterpret_cast<uintptr_t>(&aProcess),
            reinterpret_cast<uintptr_t>(slot.data), std::bit_cast<uint32_t>(slot.packageStartTime)};
}

bool Camera(ActorCopies& aActors, const SceneTarget& aTarget)
{
    auto* camera = PlayerCamera::Get();
    if (!camera)
        return false;
    const auto actor = aTarget.copy      ? aActors.Resolve(*aTarget.copy)
                       : aTarget.source  ? Reference(*aTarget.source)
                       : aTarget.restore ? Reference(aTarget.restore)
                                         : Reference{};
    auto* target = actor.Get();
    if (!target || !target->GetNiNode())
    {
        if (aTarget.copy || aTarget.source)
            return false;
        target = PlayerCharacter::Get();
    }
    if (!target)
        return false;
    camera->SetTarget(target);
    return true;
}
} // namespace

ScreenView PlayerScreen::Read() const
{
    ScreenView seen;
    const auto* map = BSInputEnableManager::Get();
    if (const auto* controls = PlayerControls::GetInstance(); controls && map)
    {
        ENGINE_FUNCTION(activate, 55568);
        ENGINE_FUNCTION(journal, 55569);
        seen.enabled = m_enabled(map->enabledControls) & Control::map;
        if (!controls->Data.povScriptMode)
            seen.enabled |= Control::scriptPov;
        if (!controls->Data.povBeastMode)
            seen.enabled |= Control::beastPov;
        if (activate())
            seen.enabled |= Control::activate;
        if (journal())
            seen.enabled |= Control::journal;
    }
    if (const auto* player = PlayerCharacter::Get())
        seen.driven = (player->playerFlags2 & 8) != 0;
    if (const auto* camera = PlayerCamera::Get())
    {
        seen.target = camera->cameraTarget;
        seen.first = camera->state && camera->state->id == TESCameraState::kFirstPerson;
    }
    return seen;
}

ScreenImages PlayerScreen::Images() const
{
    return ReadScreenImages();
}

ScreenImages ReadScreenImages()
{
    auto* world = TES::Get();
    const auto* now = ImageClock();
    if (!world || !now)
        return {};
    ScreenImages images;
    for (auto* instance : world->activeImageSpaceModifiers)
    {
        const auto* image = AppliedImage(*instance);
        if (!image)
            continue;
        ImageTime time;
        time.excluded = image->flags & ImageSpaceModifierInstanceForm::kSkipSave;
        if (image->pImod->animated)
        {
            time.duration = image->pImod->duration;
            if (image->started > ImageSpaceModifierInstanceForm::kNotStarted)
                time.elapsed = *now - image->started;
        }
        images[image->pImod->formID] = time;
    }
    return images;
}

ScenePlayer PlayerScreen::Stage(const Location& aHost) const
{
    auto* ui = UI::Get();
    auto* player = PlayerCharacter::Get();
    // Use Movement's CellKey on both sides. Generated exterior forms are private to each game.
    const auto here = m_actors.ReadPlayerPlace();
    if (!ui || !player || !here || !player->parentCell || !player->currentProcess || !player->movementDrivenControl)
        return {};
    SubjectId exterior{};
    if (here->cell != aHost.cell && !player->parentCell->IsInterior())
        if (const auto* cell = ActorCopies::ArrivalCell(aHost, 0); cell && !cell->IsInterior())
            exterior = aHost.cell;
    const auto* current = player->currentProcess->currentPackage.package;
    return {.cell = here->cell,
            .attachedExterior = exterior,
            .running = Running(*player->currentProcess),
            .idle = !current || current->packType == TESPackage::kDoNothing,
            .driven = (player->playerFlags2 & 8) != 0,
            .dead = player->IsDead(),
            .mounted = player->GetRiddenMount() != nullptr,
            .paired = player->InPair() || player->IsInKillMove(),
            .knocked = player->actorState.GetKnockState() != 0 || here->lying,
            .travelling = player->queuedTarget.Valid,
            .menu = ReadMenuInput(*ui)};
}

std::optional<PackageSlot> PlayerScreen::StartPackage(uint32_t aForm)
{
    auto* player = PlayerCharacter::Get();
    auto* package = Cast<TESPackage>(TESForm::GetById(aForm));
    if (!player || !player->currentProcess || !package || package->IsTemporary() || package->IsDeleted())
        return {};
    const auto* current = player->currentProcess->currentPackage.package;
    if (current && (current == package || current->packType != TESPackage::kDoNothing))
        return {};
    player->PutOwnerPackage(package);
    if (!player->currentProcess || player->currentProcess->currentPackage.package != package)
        return {};
    return Running(*player->currentProcess);
}

void PlayerScreen::EndPackage(PackageSlot aSlot)
{
    auto* player = PlayerCharacter::Get();
    if (!player || !player->currentProcess || Running(*player->currentProcess) != aSlot)
        return;
    // 40586 releases movement control only. 38959 ends the old data even when given no successor.
    ENGINE_FUNCTION(clear, 38959);
    clear(&player->currentProcess->currentPackage, nullptr, nullptr, player);
}

bool PlayerScreen::Play(const ScreenEffect& aEffect, const SceneTarget* apTarget)
{
    const auto flags = aEffect.flags;
    switch (aEffect.op)
    {
    case ScreenOp::Idle:
        return PlayIdle(aEffect.form);
    case ScreenOp::Animation:
        return PlayAnimation(aEffect.text);
    case ScreenOp::SavedControls:
        return false; // Playback reconciles the save before issuing an ordinary toggle.
    case ScreenOp::Controls:
        return Toggle(flags, aEffect.release);
    case ScreenOp::Perspective:
        return SetPerspective(flags != 0);
    case ScreenOp::Camera:
        return apTarget && Camera(m_actors, *apTarget);
    case ScreenOp::Driven:
        return SetDriven(!aEffect.release);
    case ScreenOp::Cart: {
        ENGINE_FUNCTION(cart, 55498);
        cart(nullptr, 0, nullptr, !aEffect.release);
        break;
    }
    case ScreenOp::Fade: {
        ENGINE_FUNCTION(fade, 55456);
        fade(nullptr, 0, nullptr, !aEffect.release, flags != 0, aEffect.strength, aEffect.duration);
        break;
    }
    case ScreenOp::Music: {
        auto* music = ResolveForm(aEffect.form, FormType::MusicType);
        if (!music)
            return false;
        ENGINE_FUNCTION(add, 55273);
        ENGINE_FUNCTION(remove, 55274);
        (aEffect.release ? remove.Get() : add.Get())(nullptr, 0, music);
        break;
    }
    case ScreenOp::Image:
        return PlayImage(aEffect);
    case ScreenOp::Blend:
        return BlendImage(aEffect);
    case ScreenOp::Shake: {
        ENGINE_FUNCTION(shake, 55494);
        if (!PlayerCharacter::Get())
            return false;
        shake(nullptr, 0, nullptr, nullptr, aEffect.strength, aEffect.duration);
        break;
    }
    case ScreenOp::Rumble: {
        ENGINE_FUNCTION(rumble, 55495);
        rumble(nullptr, 0, nullptr, aEffect.strength, aEffect.second, aEffect.duration);
        break;
    }
    case ScreenOp::Blood: {
        ENGINE_FUNCTION(blood, 55584);
        blood(nullptr, 0, nullptr, flags);
        break;
    }
    case ScreenOp::Film: {
        ENGINE_FUNCTION(film, 55488);
        film(nullptr, 0, nullptr, BSFixedString(aEffect.text.c_str()), flags & 1, flags & 2, flags & 4, flags & 8);
        break;
    }
    case ScreenOp::Notice: {
        ENGINE_FUNCTION(notice, 52933);
        notice(aEffect.text.c_str(), nullptr, true);
        break;
    }
    case ScreenOp::Help: {
        auto* message = ResolveForm(aEffect.form, FormType::Message);
        if (!message)
            return false;
        ENGINE_FUNCTION(help, 55256);
        help(nullptr, 0, message, BSFixedString(aEffect.text.c_str()), aEffect.strength, aEffect.duration,
             std::bit_cast<int32_t>(flags));
        break;
    }
    case ScreenOp::ResetHelp: {
        ENGINE_FUNCTION(reset, 55272);
        reset(nullptr, 0, nullptr, BSFixedString(aEffect.text.c_str()));
        break;
    }
    }
    return true;
}
} // namespace Coop::Native
