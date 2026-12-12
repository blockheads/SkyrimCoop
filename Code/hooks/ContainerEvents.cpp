#include <ContainerEvents.h>

#include <Events.h>
#include <Events/EventDispatcher.h>
#include <TESObjectREFR.h>

namespace ContainerEvents
{
namespace
{
Moved s_moved;
Equipped s_equipped;
bool s_registered{};

struct ContainerSink final : BSTEventSink<TESContainerChangedEvent>
{
    BSTEventResult OnEvent(const TESContainerChangedEvent* apEvent,
                           const EventDispatcher<TESContainerChangedEvent>*) override
    {
        if (apEvent)
            s_moved(apEvent->oldContainerID, apEvent->newContainerID, apEvent->baseObjectID);
        return BSTEventResult::kOk;
    }
};

struct EquipSink final : BSTEventSink<TESEquipEvent>
{
    BSTEventResult OnEvent(const TESEquipEvent* apEvent, const EventDispatcher<TESEquipEvent>*) override
    {
        if (apEvent && apEvent->actor)
            s_equipped(apEvent->actor->formID, apEvent->baseObject);
        return BSTEventResult::kOk;
    }
};

ContainerSink s_containers;
EquipSink s_equips;
} // namespace

void Configure(Moved aMoved, Equipped aEquipped) noexcept
{
    s_moved = aMoved;
    s_equipped = aEquipped;
}

void Start() noexcept
{
    auto* events = EventDispatcherManager::Get();
    if (!events || s_registered)
        return;
    events->containerChangedEvent.RegisterSink(&s_containers);
    events->equipEvent.RegisterSink(&s_equips);
    s_registered = true;
}

void Stop() noexcept
{
    auto* events = EventDispatcherManager::Get();
    if (!events || !s_registered)
        return;
    events->containerChangedEvent.UnRegisterSink(&s_containers);
    events->equipEvent.UnRegisterSink(&s_equips);
    s_registered = false;
}
} // namespace ContainerEvents
