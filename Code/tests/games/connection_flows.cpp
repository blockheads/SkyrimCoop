#include <fake/SaveGames.h>
#include <type_traits>
using namespace Coop;
using namespace Coop::Tests;

static_assert(!std::is_default_constructible_v<GameLoop> && !std::is_aggregate_v<GameLoop>);

TEST_CASE_METHOD(SaveGames, "One authenticated connection survives installation and rewind, an old pickup does not",
                 "[join][load][req:features/session:R3]")
{
    const auto earlier = SaveNow();
    REQUIRE(host.Enter(ben, brought));
    const auto toHost = host.Bind(ben);
    const auto toGuest = guest.Bind(ana);
    const auto advance = [&](int frames) {
        for (int i = 0; i < frames; ++i)
        {
            for (auto& packet : guest.Outgoing())
                toHost.Receive(std::move(packet.bytes));
            host.UpdateAt(now);
            for (auto& packet : host.Outgoing())
                toGuest.Receive(std::move(packet.bytes));
            guest.UpdateAt(now);
            host.BetweenFrames();
            guest.BetweenFrames();
            ++now;
        }
    };

    advance(3);
    PickUp();
    advance(25);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    Tap(guest);
    auto delayed = guest.Outgoing();
    REQUIRE(delayed.size() == 1);

    REQUIRE(host.Load(rewindWorld, earlier));
    advance(30);
    REQUIRE(guest.World() == rewindWorld);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    toHost.Receive(std::move(delayed.front().bytes));
    advance(4);
    CHECK(guest.Items().Status()->objects.at(cup).present);
    CHECK(awayBag.bag[plainMug] == 0);
    Tap(guest);
    advance(5);
    CHECK_FALSE(guest.Items().Status()->objects.at(cup).present);
    CHECK(awayBag.bag[plainMug] == 1);
}
