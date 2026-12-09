#pragma once

#include <NoCopyMove.h>
#include <core/Listen.h>
#include <dialogue/PickerMenus.h>

struct TransportService;
struct DialogueService;
struct NotifyRoutedCall;
struct MenuEvent;
struct UpdateEvent;
struct DisconnectedEvent;

// Every game's side of PickerMenus: the host's call for this game's player, held until its dialogue menu is closed,
// run, and its close told to the host (HostPickerMenus).
struct PickerMenuService
{
    PickerMenuService(entt::dispatcher& aDispatcher, TransportService& aTransport, DialogueService& aDialogue) noexcept;
    ~PickerMenuService() noexcept = default;
    NO_COPY_MOVE(PickerMenuService);

  private:
    void OnCall(const NotifyRoutedCall& acMessage) noexcept;
    void OnMenu(const MenuEvent& acEvent) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    // acRefused: kRefuse's call's self.
    void Act(PickerMenus::Do aDo, const ScriptValue& acRefused = {}) noexcept;
    PickerMenus::Do DoOne(PickerMenus::Do aDo, const ScriptValue& acRefused) noexcept;
    void SendClosed(const ScriptValue& acReference) noexcept;

    TransportService& m_transport;
    DialogueService& m_dialogue;
    PickerMenus m_menus;
    std::vector<entt::scoped_connection> m_connections;
};
