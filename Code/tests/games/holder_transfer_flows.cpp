#include <fake/ActorGames.h>
#include <fake/FakeHolders.h>

namespace
{
using namespace Coop;
using namespace Coop::Tests;
constexpr HolderMenu chest{0x1A001, 71};
constexpr ActorLife thirdBody{SubjectId{0x300000002}, LifeId{1}};
const StackKey sword{ItemId{0x12EB7}};

struct Player
{
    FakeInventory items;
    FakeCopies actors;
    FakeHolders menus;
    Game game;
    Player(PlayerId aPlayer, ActorLife aBody)
        : game(world, aPlayer, ana, aBody, {.inventory = items, .copies = &actors, .holders = &menus})
    {
        menus.objects[chest.form].handle = chest.handle;
    }
    Bag& Contents()
    {
        return menus.objects.at(chest.form).items;
    }
    void Open(HolderMenu aMenu = chest)
    {
        game.Holders().Use({aMenu});
    }
    void Move(HolderAction aAction, int32_t aCount, const StackKey& aItem = sword, HolderMenu aMenu = chest)
    {
        game.Holders().Use({aMenu, HolderMove{aAction, {aItem, aCount}}});
    }
};

struct Players
{
    Player host{ana, first}, one{ben, second}, two{cy, thirdBody};
    bool together{true};
    uint64_t now{};
    explicit Players(const Bag& aBag = {})
    {
        REQUIRE(host.game.Join(ana, {first}));
        REQUIRE(host.game.Join(ben, {second}, aBag));
        REQUIRE(host.game.Join(cy, {thirdBody}));
        Settle();
    }
    void Step()
    {
        now += 100;
        if (together)
            for (auto& packet : one.game.Outgoing())
                host.game.Bind(ben).Receive(std::move(packet.bytes));
        for (auto& packet : two.game.Outgoing())
            host.game.Bind(cy).Receive(std::move(packet.bytes));
        host.game.UpdateAt(now);
        for (auto& packet : host.game.Outgoing())
            (packet.destination == ben ? one : two).game.Bind(ana).Receive(std::move(packet.bytes));
        one.game.UpdateAt(now);
        two.game.UpdateAt(now);
        host.game.BetweenFrames();
        one.game.BetweenFrames();
        two.game.BetweenFrames();
    }
    void Settle()
    {
        for (int i = 0; i < 12; ++i)
            Step();
    }
};
} // namespace

TEST_CASE("A guest takes part of an exact stack and stores it again", "[container-transfer]")
{
    Players p;
    auto named = sword;
    named.name = "Ash";
    named.health = 1.4f;
    named.charge = 30;
    named.enchantment = ItemId{72};
    p.host.Contents() = {{sword, 1}, {named, 5}};
    p.one.Open();
    p.two.Open();
    p.Settle();
    CHECK(p.one.Contents() == p.host.Contents());
    p.host.menus.chunk = 2;
    p.one.Move(HolderAction::Take, 3, named);
    p.Settle();
    CHECK(p.one.items.bag.at(named) == 3);
    CHECK(p.host.Contents().at(named) == 2);
    p.one.Move(HolderAction::Store, 2, named);
    p.Settle();
    CHECK(p.one.items.bag.at(named) == 1);
    CHECK(p.host.Contents() == Bag{{sword, 1}, {named, 4}});
    CHECK(p.two.Contents() == p.host.Contents());
}

TEST_CASE("Take All uses the host's fresh roll and theft marks only the unowned non-gold stack", "[container-transfer]")
{
    Players p;
    auto owned = sword;
    owned.owner = ItemId{17};
    p.host.menus.objects.at(chest.form).owner = ItemId{0x1347B};
    p.host.Contents() = {{sword, 1}, {owned, 1}, {goldStack, 20}};
    p.one.Contents() = {{StackKey{ItemId{77}}, 2}};
    p.one.Open();
    p.Settle();
    REQUIRE(p.one.Contents() == p.host.Contents());
    for (const auto& [item, count] : p.one.Contents())
        p.one.Move(HolderAction::Steal, count, item);
    p.Settle();
    auto stolen = sword;
    stolen.owner = ItemId{0x1347B};
    CHECK(p.one.items.bag == Bag{{stolen, 1}, {owned, 1}, {goldStack, 20}});
    CHECK(p.host.items.bag.empty());
    CHECK(p.two.items.bag.empty());
    CHECK(p.host.Contents().empty());
    CHECK(p.one.Contents().empty());
    CHECK(p.two.Contents().empty());
}

TEST_CASE("Two stores of the last sword spend it once even before the bag notice arrives", "[container-transfer]")
{
    Players p({{sword, 1}});
    p.one.Open();
    p.one.Move(HolderAction::Store, 1);
    p.one.Move(HolderAction::Store, 1);
    p.Settle();
    CHECK(p.host.Contents() == Bag{{sword, 1}});
    CHECK(p.host.game.HostItems()->CountStack(ben, sword) == 0);
    CHECK(p.one.items.bag[sword] == 0);
}

TEST_CASE("Host and guests share one order while reading the last item", "[container-transfer]")
{
    Players p;
    p.host.Contents()[sword] = 1;
    p.host.Open();
    p.one.Open();
    p.two.Open();
    p.Settle();
    p.host.menus.reading = true;
    p.one.Move(HolderAction::Take, 1);
    p.Settle();
    SECTION("The host also presses")
    {
        p.host.Move(HolderAction::Take, 1);
    }
    SECTION("Another guest also presses")
    {
        p.two.Move(HolderAction::Take, 1);
    }
    p.Settle();
    CHECK(p.host.menus.writes == 0);
    CHECK(p.one.items.bag.empty());
    p.two.menus.reading = true;
    p.host.menus.reading = false;
    p.Settle();
    CHECK(p.host.menus.writes == 1);
    CHECK(p.one.items.bag.at(sword) == 1);
    CHECK(p.two.Contents().at(sword) == 1);
    CHECK(p.host.items.bag.empty());
    CHECK(p.two.items.bag.empty());
    p.two.menus.reading = false;
    p.Settle();
    CHECK(p.two.Contents().empty());
    CHECK(p.two.menus.Hover());
    CHECK(p.host.menus.Hover());
}

TEST_CASE("A stale selection and a refused native change cannot grant an item", "[container-transfer]")
{
    Players p;
    p.host.Contents()[sword] = 1;
    p.one.Open();
    p.Settle();
    SECTION("A script took the stack while the menu was open")
    {
        p.host.Contents().clear();
        p.host.game.Holders().Changed(chest.form);
    }
    SECTION("The native removal made no progress")
    {
        p.host.menus.refuse = true;
    }
    p.one.Move(HolderAction::Take, 1);
    p.Settle();
    CHECK(p.one.items.bag.empty());
    CHECK(p.one.Contents() == p.host.Contents());
    CHECK(p.host.menus.writes == 0);
}

TEST_CASE("A pending transfer cannot outlive the opener or the holder", "[container-transfer]")
{
    Players p;
    p.host.Contents()[sword] = 2;
    p.one.Open();
    p.Settle();
    p.host.menus.reading = true;
    p.one.Move(HolderAction::Take, 1);
    p.Settle();
    SECTION("A replacement reuses the same form")
    {
        ++p.host.menus.objects.at(chest.form).handle;
    }
    SECTION("The opener died")
    {
        p.host.game.SetPlayer(ben, {second, false});
    }
    SECTION("The opener left")
    {
        p.host.game.Leave(ben);
        p.together = false;
    }
    p.host.menus.reading = false;
    p.Settle();
    CHECK(p.host.Contents().at(sword) == 2);
    CHECK(p.one.items.bag.empty());
}

TEST_CASE("The same request, retransmitted during a reader wait, takes only once", "[container-transfer]")
{
    Players p;
    p.host.Contents()[sword] = 3;
    p.one.Open();
    p.Settle();
    p.one.Move(HolderAction::Take, 1);
    p.one.game.Update();
    p.one.game.BetweenFrames();
    auto packets = p.one.game.Outgoing();
    REQUIRE_FALSE(packets.empty());
    for (const auto& packet : packets)
    {
        p.host.game.Bind(ben).Receive(packet.bytes);
        p.host.game.Bind(ben).Receive(packet.bytes);
    }
    p.host.menus.reading = true;
    p.Step();
    p.host.menus.reading = false;
    p.host.menus.duringWrite = [&] { p.host.game.BetweenFrames(); };
    p.Settle();
    CHECK(p.one.items.bag.at(sword) == 1);
    CHECK(p.host.Contents().at(sword) == 2);
}

TEST_CASE("Looting a created corpse uses its life and each game's own form", "[container-transfer]")
{
    Players p;
    constexpr uint32_t form = 0xFF123456;
    auto dead = Dressed(guard);
    dead.state.dead = true;
    p.host.actors.population = std::vector<NpcObservation>{{form, 91, dead}};
    p.host.menus.objects[form] = {91, {}, {{sword, 1}}};
    p.Settle();
    const auto& key = p.one.actors.actors.at(NpcSubject(form)).key;
    const HolderMenu corpse{key.form, 92, true};
    p.one.menus.objects[key.form].handle = corpse.handle;
    p.one.Open(corpse);
    p.Settle();
    REQUIRE(p.one.menus.objects.at(key.form).items.at(sword) == 1);
    p.one.Move(HolderAction::Take, 1, sword, corpse);
    p.Settle();
    CHECK(p.one.items.bag.at(sword) == 1);
    CHECK(p.host.menus.objects.at(form).items.empty());
    CHECK(p.one.menus.objects.at(key.form).items.empty());
    CHECK(p.one.menus.Hover());
}
