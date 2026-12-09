#include <dialogue/PickerMenuService.h>

#include <GameClock.h>
#include <Structs/DialogueMessages.h>
#include <Structs/ScriptMessages.h>
#include <core/DisconnectedEvent.h>
#include <core/MenuEvent.h>
#include <core/Profile.h>
#include <core/TransportService.h>
#include <core/UpdateEvent.h>
#include <dialogue/DialogueService.h>

#include <spdlog/spdlog.h>

PickerMenuService::PickerMenuService(entt::dispatcher& aDispatcher, TransportService& aTransport,
                                     DialogueService& aDialogue) noexcept
    : m_transport(aTransport), m_dialogue(aDialogue)
{
    Listen<NotifyRoutedCall, &PickerMenuService::OnCall>(m_connections, aDispatcher, this);
    Listen<MenuEvent, &PickerMenuService::OnMenu>(m_connections, aDispatcher, this);
    Listen<UpdateEvent, &PickerMenuService::OnUpdate>(m_connections, aDispatcher, this);
    Listen<DisconnectedEvent, &PickerMenuService::OnDisconnected>(m_connections, aDispatcher, this);
}

void PickerMenuService::OnCall(const NotifyRoutedCall& acMessage) noexcept
{
    if (acMessage.To != CallTo::kPicker)
        return;
    spdlog::info("PickerMenus: the host's line opens {}.{} for this game's player", acMessage.Call.Class,
                 acMessage.Call.Function);
    Act(m_menus.Arrived(acMessage.Call, m_dialogue.Bridge().IsMenuOpen(), GameClock::Now()), acMessage.Call.Self);
}

void PickerMenuService::OnMenu(const MenuEvent& acEvent) noexcept
{
    Act(m_menus.Menu(acEvent.Menu, acEvent.Opening, m_dialogue.InConversation()));
    // Posted after the UI changed: a closed dialogue menu reads closed here.
    if (!acEvent.Opening)
        Act(m_menus.DialogueMenu(m_dialogue.Bridge().IsMenuOpen()));
}

void PickerMenuService::OnUpdate(const UpdateEvent&) noexcept
{
    PROFILE_ZONE("PickerMenuService::OnUpdate");
    Act(m_menus.Tick(GameClock::Now()));
}

void PickerMenuService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_menus.Forget();
}

void PickerMenuService::Act(PickerMenus::Do aDo, const ScriptValue& acRefused) noexcept
{
    while (aDo != PickerMenus::Do::kNothing)
        aDo = DoOne(aDo, acRefused);
}

// One decision done; what PickerMenus decides next from it.
PickerMenus::Do PickerMenuService::DoOne(PickerMenus::Do aDo, const ScriptValue& acRefused) noexcept
{
    using enum PickerMenus::Do;
    switch (aDo)
    {
    case kNothing: return kNothing;
    case kRefuse: SendClosed(acRefused); return kNothing;
    case kSuspend: m_dialogue.Suspend(); return m_menus.DialogueMenu(m_dialogue.Bridge().IsMenuOpen());
    case kRun:
        m_dialogue.Suspend();
        if (m_dialogue.Bridge().RunMenuCall(m_menus.Call()))
            return kNothing;
        spdlog::warn("PickerMenus: {}.{} did not run here", m_menus.Call().Class, m_menus.Call().Function);
        return m_menus.Failed();
    case kRelease:
        spdlog::info("PickerMenus: {}.{}'s menu closed, or never opened", m_menus.Call().Class, m_menus.Call().Function);
        SendClosed(m_menus.Call().Self);
        m_dialogue.Resume();
        return kNothing;
    case kResume: m_dialogue.Resume(); return kNothing;
    }
    return kNothing;
}

void PickerMenuService::SendClosed(const ScriptValue& acReference) noexcept
{
    PickerMenuClosedRequest closed;
    closed.Reference = acReference;
    m_transport.Send(closed);
}
