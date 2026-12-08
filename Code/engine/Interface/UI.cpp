#include <Interface/IMenu.h>
#include <HookSwitch.h>
#include <Interface/UI.h>
#include <Interface/MenuPauseRules.h>
#include <Misc/BSFixedString.h>
#include <Events/EventDispatcher.h>
#include <Interface/MenuOpenCloseEvent.h>
#include <core/World.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>
#include <Hooks/Memory.h>
#include <Hooks/FunctionHook.h>
#include <Functions/Interface.h>
#include <Functions/Misc.h>

UI* UI::Get()
{
    POINTER_SKYRIMSE(UI*, s_instance, 400327);
    return *s_instance.Get();
}

EventDispatcher<MenuOpenCloseEvent>* UI::MenuOpenCloseSource() noexcept
{
    static_assert(sizeof(EventDispatcher<MenuOpenCloseEvent>) == 0x58 && sizeof(pad_0) >= 0x8 + 0x58);
    return reinterpret_cast<EventDispatcher<MenuOpenCloseEvent>*>(pad_0 + 0x8);
}

bool UI::GetMenuOpen(const BSFixedString& acName) const
{
    if (acName.data == nullptr)
        return false;
    ENGINE_FUNCTION(s_isMenuOpen, 82074);

    return s_isMenuOpen.Get()(this, acName);
}

BSFixedString* UI::LookupMenuNameByInstance(IMenu* apMenu)
{
    for (auto& it : menuMap)
    {
        if (it.value.spMenu == apMenu)
            return &it.key;
    }
    return nullptr;
}

IMenu* UI::FindMenuByName(const BSFixedString& acName)
{
    for (const auto& it : menuMap)
    {
        if (it.key == acName.AsAscii())
            return it.value.spMenu;
    }
    return nullptr;
}

static_assert(MenuPauseRules::kPauseFlags ==
              (IMenu::kPausesGame | IMenu::kFreezeFrameBackground | IMenu::kFreezeFramePause));

namespace
{
// UI::ProcessMessages (82082+0x682): searches the stack, returning whether the menu is already on it.
bool (*UI_FindOnStack)(UI*, IMenu*, IMenu***);

bool UI_FindOnStack_Hook(UI* apSelf, IMenu* apMenu, IMenu*** appFoundItem)
{
    const bool cOnStack = UI_FindOnStack(apSelf, apMenu, appFoundItem);
    if (apMenu && !cOnStack && entt::locator<World>::has_value())
    {
        if (const auto* cpName = apSelf->LookupMenuNameByInstance(apMenu))
            apMenu->uiMenuFlags = MenuPauseRules::Flags(cpName->AsAscii(), apMenu->uiMenuFlags,
                                                      World::Connected());
    }
    return cOnStack;
}
} // namespace

UIMessageQueue* UIMessageQueue::Get() noexcept
{
    POINTER_SKYRIMSE(UIMessageQueue*, s_singleton, 400445);
    return *s_singleton.Get();
}

BSUIMessageData* UIMessageQueue::CreateData() noexcept
{
    ENGINE_FUNCTION(s_create, 35855);
    const BSFixedString cType("BSUIMessageData");
    return s_create.Get()(&cType);
}

void UIMessageQueue::AddMessage(const BSFixedString& acMenu, UIMessage::UI_MESSAGE_TYPE aType, BSUIMessageData* apData) noexcept
{
    ENGINE_FUNCTION(s_addMessage, 13631);
    s_addMessage.Get()(this, &acMenu, aType, apData);
}

namespace
{
Hooks::Initializer s_s(
    []
    {
        const HookGate cGate(__FILE__);
        const VersionDbPtr<uint8_t> ProcessHook(82082);
        Hooks::SwapCall(ProcessHook.Get() + 0x682, UI_FindOnStack, &UI_FindOnStack_Hook);

        // Ignore startup movie
        // TODO: Move me later.
        const VersionDbPtr<uint8_t> MainInit(36548);
        Hooks::Put<uint8_t>(MainInit.Get() + 0xFE, 0xEB);

        // Credits to Skyrim Souls RE for this fix.
        // Allows the favorites menu to be numbered during connect.
        const VersionDbPtr<uint8_t> FavoritesCanProcess(51538);
        Hooks::Put<uint16_t>(FavoritesCanProcess.Get() + 0x15, 0x9090);

        // This kills the loading spinner
        // Hooks::Put<uint8_t>(0x1405D51C1, 0xEB);
        // Hooks::Nop(0x1405D51A2, 5);

        // use 8 threads by default!
        // Hooks::Put<uint8_t>(0x141E45770, 8);
    });
} // namespace
