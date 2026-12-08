#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Actor.h>
#include <BSCore/LockOrder.h>
#include <Interface/IMenu.h>
#include <Interface/ItemMenuWatch.h>
#include <Interface/Menus/ItemMenus.h>
#include <Interface/MenuAutoClose.h>
#include <world/LidUnposedEvent.h>
#include <Interface/Menus/LockpickingMenu.h>
#include <Interface/Menus/MapMenu.h>
#include <Interface/MenuPauseRules.h>
#include <core/MainLoopTasks.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <RuntimeVersion.h>
#include <NetImmerse/NiNode.h>
#include <NetImmerse/NiPointer.h>
#include <core/World.h>
#include <Functions/Core.h>
#include <Functions/Interface.h>


namespace
{
bool InSession() noexcept
{
    return entt::locator<World>::has_value() && World::Get().GetTransport().IsConnected();
}

bool MapRuns() noexcept
{
    UI* pUI = UI::Get();
    const auto* cpMap = pUI && pUI->GetMenuOpen("MapMenu") ? pUI->FindMenuByName("MapMenu") : nullptr;
    return InSession() && cpMap && !cpMap->PausesGame();
}

// A container's or merchant's live menu closes when its target goes, dies or leaves (Skyrim Souls RE's
// AutoCloseManager): watched from the menu's kShow, checked each frame (UpdatePlayer; barter gets no kUpdate).
struct AutoClosed
{
    const char* Name{};
    ItemMenuWatch::Kind Kind{};
    uint32_t (*TargetHandle)(){};
    MenuAutoClose::Watch Watch{};
    bool Watching{};
};

MenuAutoClose::Target TargetOf(uint32_t aHandle) noexcept
{
    TESObjectREFR* pTarget = aHandle ? TESObjectREFR::GetByHandle(aHandle) : nullptr;
    const auto* pPlayer = PlayerCharacter::Get();
    if (!pTarget || !pPlayer)
        return {.Gone = true};
    MenuAutoClose::Target target{.Gone = pTarget->IsDisabled() || pTarget->IsDeleted()};
    if (const auto* pActor = Cast<Actor>(pTarget))
    {
        target.Actor = true;
        target.Dead = pActor->IsDead();
    }
    const float cX = pTarget->position.x - pPlayer->position.x, cY = pTarget->position.y - pPlayer->position.y,
                cZ = pTarget->position.z - pPlayer->position.z;
    target.Distance = std::sqrt(cX * cX + cY * cY + cZ * cZ);
    return target;
}

void Watch(AutoClosed& aMenu, IMenu* apMenu, const UIMessage& aMessage)
{
    if (aMessage.eType == UIMessage::kShow)
    {
        ItemMenuWatch::Shown(aMenu.Kind, apMenu);
        aMenu.Watching = InSession();
        if (aMenu.Watching)
            aMenu.Watch = MenuAutoClose::Open(TargetOf(aMenu.TargetHandle()));
    }
    else if (aMessage.eType == UIMessage::kHide || aMessage.eType == UIMessage::kForceHide)
    {
        ItemMenuWatch::Hidden(aMenu.Kind);
        aMenu.Watching = false;
    }
}

// Out of line: UpdatePlayer's own frames are pass-through for the lock checker, this is ours.
__declspec(noinline) void CheckWatched(AutoClosed& aMenu) noexcept
{
    if (!aMenu.Watching || !InSession())
        return;
    const auto cTarget = TargetOf(aMenu.TargetHandle());
    if (const auto cWhy = MenuAutoClose::Check(aMenu.Watch, cTarget); !cWhy.empty())
    {
        spdlog::info("LiveMenus: closing {}: {}", aMenu.Name, cWhy);
        // A gone chest has no 3D: the menu's close (51125 -> OpenOrClose 14284) only flips its open state.
        if (const TESObjectREFR* pTarget = cTarget.Gone && std::string_view(aMenu.Name) == "ContainerMenu" ? TESObjectREFR::GetByHandle(aMenu.TargetHandle()) : nullptr)
            World::Post(LidUnposedEvent{pTarget->formID});
        aMenu.Watching = false;
        if (auto* pQueue = UIMessageQueue::Get())
            pQueue->AddMessage(aMenu.Name, UIMessage::kHide, nullptr);
    }
}

AutoClosed s_container{"ContainerMenu", ItemMenuWatch::Kind::Container, &ContainerMenu::GetTargetRefHandle};
AutoClosed s_barter{"BarterMenu", ItemMenuWatch::Kind::Barter, &BarterMenu::GetTargetRefHandle};

struct ContainerProcess : Hooks::Detour<51126>
{
    static UI_MESSAGE_RESULTS Hook(IMenu* apMenu, UIMessage& aMessage)
    {
        Watch(s_container, apMenu, aMessage);
        return Real(apMenu, aMessage);
    }
};

struct BarterProcess : Hooks::Detour<50945>
{
    static UI_MESSAGE_RESULTS Hook(IMenu* apMenu, UIMessage& aMessage)
    {
        Watch(s_barter, apMenu, aMessage);
        return Real(apMenu, aMessage);
    }
};

// InventoryMenu lists the player's stacks too (ItemMenuWatch); no target to auto-close on.
struct InventoryProcess : Hooks::Detour<51848>
{
    static UI_MESSAGE_RESULTS Hook(IMenu* apMenu, UIMessage& aMessage)
    {
        if (aMessage.eType == UIMessage::kShow)
            ItemMenuWatch::Shown(ItemMenuWatch::Kind::Inventory, apMenu);
        else if (aMessage.eType == UIMessage::kHide || aMessage.eType == UIMessage::kForceHide)
            ItemMenuWatch::Hidden(ItemMenuWatch::Kind::Inventory);
        return Real(apMenu, aMessage);
    }
};

// Main::UpdatePlayer (36581+0x7A) only tests this result for zero; the map still needs the player update.
uintptr_t HasPlayerModel(PlayerCharacter* apPlayer)
{
    return apPlayer->GetNiNode() || MapRuns();
}

NiPointer<NiNode> s_hiddenModel{}; // held: a freed model's address must not match a new one
bool s_wasHidden{};

struct UpdatePlayer : Hooks::Detour<36581>
{
    static uint64_t Hook(void* apMain)
    {
        const auto* pPlayer = PlayerCharacter::Get();
        auto* pModel = pPlayer ? pPlayer->firstPerson3D : nullptr;
        if (pModel && pModel == s_hiddenModel.object)
            pModel->flags = (pModel->flags & ~1u) | static_cast<uint32_t>(s_wasHidden);
        s_hiddenModel = static_cast<NiNode*>(nullptr); // let go
        const uint64_t cResult = Real(apMain);
        CheckWatched(s_container);
        CheckWatched(s_barter);
        pPlayer = PlayerCharacter::Get();
        pModel = pPlayer ? pPlayer->firstPerson3D : nullptr;
        if (pModel && MapRuns())
        {
            s_hiddenModel = pModel;
            s_wasHidden = (pModel->flags & 1) != 0;
            pModel->flags |= 1;
        }
        return cResult;
    }
};

using TFreezeBackground = void(void*);
TFreezeBackground* RealFreezeBackground{};

void FreezeMapBackground(void* apState)
{
    if (!MapRuns())
        RealFreezeBackground(apState);
}

struct LocalMap : Hooks::Detour<53112>
{
    static uint64_t Hook(MapMenu* apMenu, bool aShown)
    {
        const uint64_t cResult = Real(apMenu, aShown);
        if (InSession() && !apMenu->PausesGame())
            apMenu->ClearFlag(IMenu::kFreezeFrameBackground);
        return cResult;
    }
};

struct MapProcess : Hooks::Detour<53102>
{
    static UI_MESSAGE_RESULTS Hook(MapMenu* apMenu, UIMessage& aMessage)
    {
        // Skyrim Souls RE: generic updates continually restart the native map-marker pick in a live map.
        if (InSession() && !apMenu->PausesGame() && aMessage.eType == UIMessage::kUpdate && aMessage.menu != "MapMenu")
            return UI_MESSAGE_RESULTS::kHandled;
        return Real(apMenu, aMessage);
    }
};

// UI::ProcessMessages (82082) and the movies' advance (82083) run the menus' callbacks: kept apart from listed item
// changes, noted item menus marked to rebuild first (ItemMenuWatch::UiCall).
struct UiMessages : Hooks::Detour<82082>
{
    static uint64_t Hook(UI* apUI)
    {
        const ItemMenuWatch::UiCall cCall;
        return Real(apUI);
    }
};

struct UiMovies : Hooks::Detour<82083>
{
    static uint64_t Hook(UI* apUI)
    {
        const ItemMenuWatch::UiCall cCall;
        return Real(apUI);
    }
};

MenuPauseRules::MainThreadBuild s_lockpickBuild;
void BuildLockpickOnMainThread();

// LockpickingMenu::ProcessMessage (51950, vtable slot 4): a live menu's kUpdate comes from Job_UI and never builds the
// lock; one kUpdate between frames on the main thread builds it, as a paused game's would.
struct LockpickProcess : Hooks::Detour<51950>
{
    static UI_MESSAGE_RESULTS Hook(IMenu* apMenu, UIMessage& aMessage)
    {
        const auto cResult = Real(apMenu, aMessage);
        const auto* cpMenu = static_cast<const LockpickingMenu*>(apMenu);
        if (aMessage.eType == UIMessage::kUpdate && s_lockpickBuild.Ask("Lockpicking Menu", cpMenu->uiMenuFlags, cpMenu->built3D))
            MainLoopTasks::Queue(&BuildLockpickOnMainThread);
        return cResult;
    }

    // Skyrim's own message, past this hook: the main thread's one kUpdate (BuildLockpickOnMainThread).
    static UI_MESSAGE_RESULTS Plain(IMenu* apMenu, UIMessage& aMessage) { return Real(apMenu, aMessage); }
};

void BuildLockpickOnMainThread()
{
    s_lockpickBuild.Ran();
    UI* pUI = UI::Get();
    auto* pMenu = pUI && pUI->GetMenuOpen("Lockpicking Menu")
                      ? static_cast<LockpickingMenu*>(pUI->FindMenuByName("Lockpicking Menu"))
                      : nullptr;
    if (!pMenu || !MenuPauseRules::NeedsMainThreadBuild("Lockpicking Menu", pMenu->uiMenuFlags, pMenu->built3D))
        return;
    UIMessage update{};
    update.menu.Set("Lockpicking Menu");
    update.eType = UIMessage::kUpdate;
    LockpickProcess::Plain(pMenu, update);
    spdlog::info("LiveMenus: the lockpicking menu's 3D built on the main thread: {}", pMenu->built3D);
}



using TMenuMode = bool(uint32_t);
TMenuMode* RealBookMenuMode{};

bool BookMenuMode(uint32_t aMode)
{
    // BookMenu::ProcessMessage (51049) otherwise defers creating the book's 3D until the game pauses.
    return InSession() ? false : RealBookMenuMode(aMode);
}

Hooks::Initializer s_hooks([] {
    const HookGate cGate(__FILE__);
    const VersionDbPtr<uint8_t> updatePlayer(36581);
    Hooks::Nop(updatePlayer.Get() + 0x7A, 6);
    Hooks::PutCall(updatePlayer.Get() + 0x7A, &HasPlayerModel);
    Hooks::Install<UpdatePlayer>();
    // The frame's world update (the grid's cell attach and detach) runs inside: its lock orders are the engine's.
    LockOrder::IgnoreFrames(Hooks::EntryOf<UpdatePlayer>());

    // 1.6.1170: MapMenu's local-map updater sets the background flag and freezes the render frame.
    const VersionDbPtr<uint8_t> localMap(53112);
    Hooks::SwapCall(localMap.Get() + 0xC2, RealFreezeBackground, &FreezeMapBackground);
    Hooks::Install<LocalMap>();
    Hooks::Install<MapProcess>();

    // ProcessMessage, vtable slot 4 (ContainerMenu 215061, BarterMenu 214926; InventoryMenu 51848).
    Hooks::Install<ContainerProcess>();
    Hooks::Install<BarterProcess>();
    Hooks::Install<InventoryProcess>();
    Hooks::Install<UiMessages>();
    Hooks::Install<UiMovies>();

    Hooks::Install<LockpickProcess>();

    const VersionDbPtr<uint8_t> bookProcess(51049);
    constexpr ptrdiff_t cBookModeCall = SkyrimRuntime::BookModeCall;
    const VersionDbPtr<uint8_t> menuMode(35406);
    uint8_t* pCall = bookProcess.Get() + cBookModeCall;
    if (*pCall == 0xE8 && pCall + 5 + *reinterpret_cast<const int32_t*>(pCall + 1) == menuMode.Get())
        Hooks::SwapCall(pCall, RealBookMenuMode, &BookMenuMode);
    else
        spdlog::error("BookMenu: expected menu-mode call missing; keeping the engine's behavior");
});
} // namespace
