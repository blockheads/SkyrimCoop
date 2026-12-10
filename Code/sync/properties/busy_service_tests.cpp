#include <catch2/catch.hpp>

#include <Messages/CharacterMessages.h>
#include <core/DisconnectedEvent.h>
#include <properties/BusyService.h>

#include <vector>

TEST_CASE("BusyService: set and clear update both actors and emit BusyChangedEvent", "[busy]")
{
    entt::dispatcher dispatcher;
    const BusyService service(dispatcher);
    std::vector<BusyChangedEvent> events;
    struct Sink
    {
        std::vector<BusyChangedEvent>& Out;
        void On(const BusyChangedEvent& acEvent) noexcept { Out.push_back(acEvent); }
    } sink{events};
    dispatcher.sink<BusyChangedEvent>().connect<&Sink::On>(sink);

    NotifyBusy set;
    set.Kind = Payloads::Busy::kKillMove;
    set.Starter = 10;
    set.Partner = 20;
    set.Tick = 500;
    set.Set = true;
    dispatcher.trigger(set);

    const Busy* cpStarter = service.Get(10, Payloads::Busy::kKillMove);
    const Busy* cpPartner = service.Get(20, Payloads::Busy::kKillMove);
    REQUIRE(cpStarter != nullptr);
    REQUIRE(cpPartner != nullptr);
    CHECK(cpStarter->With == 20);
    CHECK(cpStarter->Starter == 10);
    CHECK(cpStarter->Tick == 500);
    CHECK(cpPartner->With == 10);
    CHECK(cpPartner->Starter == 10);
    CHECK(cpPartner->Tick == 500);
    REQUIRE(events.size() == 2);
    CHECK(events[0].Actor == 10);
    CHECK(events[0].Set);
    CHECK(events[1].Actor == 20);
    CHECK(events[1].Set);

    // Resending the same entry does not fire duplicate events.
    events.clear();
    dispatcher.trigger(set);
    CHECK(events.empty());

    // Clearing removes both entries and emits two clear events.
    NotifyBusy clear = set;
    clear.Set = false;
    dispatcher.trigger(clear);
    CHECK(service.Get(10, Payloads::Busy::kKillMove) == nullptr);
    CHECK(service.Get(20, Payloads::Busy::kKillMove) == nullptr);
    REQUIRE(events.size() == 2);
    CHECK(events[0].Actor == 10);
    CHECK_FALSE(events[0].Set);
    CHECK(events[1].Actor == 20);
    CHECK_FALSE(events[1].Set);
}

TEST_CASE("BusyService: remove character forgets its entries and disconnect clears all", "[busy]")
{
    entt::dispatcher dispatcher;
    const BusyService service(dispatcher);

    NotifyBusy set;
    set.Kind = Payloads::Busy::kKillMove;
    set.Starter = 10;
    set.Partner = 20;
    set.Tick = 500;
    set.Set = true;
    dispatcher.trigger(set);

    NotifyRemoveCharacter removed;
    removed.SessionId = 20;
    dispatcher.trigger(removed);
    CHECK(service.Get(20, Payloads::Busy::kKillMove) == nullptr);
    CHECK(service.Get(10, Payloads::Busy::kKillMove) != nullptr);

    dispatcher.trigger(DisconnectedEvent{});
    CHECK(service.Get(10, Payloads::Busy::kKillMove) == nullptr);
}
