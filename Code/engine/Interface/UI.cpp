#include <Interface/IMenu.h>
#include <Interface/UI.h>
#include <Misc/BSFixedString.h>
#include <Events/EventDispatcher.h>
#include <Interface/MenuOpenCloseEvent.h>
#include <VersionDb.h>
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

uint32_t UI::PausingMenus() const noexcept
{
    uint32_t count{};
    if (menuStack.data)
        for (const auto* menu : menuStack)
            if (menu && menu->PausesGame())
                ++count;
    return count;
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
