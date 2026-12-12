#include <algorithm>
#include <fake/SaveGames.h>
#include <game/GameInput.h>
#include <join/Images.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr NativeDrop original{0xff002f15, 0x110421};
constexpr DropSite inn{0x13487, 0, {45, 63, 89}, {0, 0, 2}};

StackKey Flask()
{
    StackKey flask{kBrewed};
    flask.mixture = Mixture{false, {{ItemId{0x3eb15}, 10, 0, 60, 2}}};
    flask.name = "Juniper";
    flask.owner = ItemId{17};
    return flask;
}

void Drop(Game& aGame, FakeInventory& aBag, const Quantity& aStack)
{
    aBag.bag.at(aStack.item) -= aStack.count;
    aBag.loose[original] = {aStack, inn};
    GameInput input;
    input.playing = true;
    input.drops.Post(original);
    input.drops.Post(original); // 19689 nested in 40454
    input.changed.Post(aStack.item.base);
    input.Deliver(aGame, true);
}
} // namespace

TEST_CASE("A partial drop has one twin per game and only the first pickup returns it",
          "[items][drops][loose][potions][req:features/items:R2]")
{
    const bool atHost = GENERATE(true, false);
    const Quantity stack{Flask(), 2};
    const Bag held{{stack.item, 3}, {plainMug, 1}};
    Party p(atHost ? held : Bag{}, atHost ? Bag{} : held);
    auto& owner = atHost ? p.home : p.away;
    auto& other = atHost ? p.away : p.home;
    owner.reader = true;
    Drop(atHost ? p.host : p.guest, owner, stack);
    p.Settle();
    CHECK(other.created == 0);
    owner.reader = false;
    p.Settle();
    REQUIRE(owner.twins.size() == 1);
    const auto id = owner.twins.begin()->first;
    CHECK(owner.twins.at(id) == original);
    CHECK(owner.created == 0);
    REQUIRE(other.created == 1);
    CHECK(other.stacks.at(id) == stack);
    CHECK(other.loose.at(other.twins.at(id)).site == inn);
    CHECK(p.authority.CountStack(atHost ? ana : ben, stack.item) == 1);
    CHECK(owner.bag.at(plainMug) == 1);

    p.guest.Items().PickUp(id);
    p.Receive();
    p.host.Items().PickUp(id);
    p.Settle();
    CHECK(p.home.pickups.empty());
    CHECK(p.away.pickups == std::vector{stack});
    CHECK_FALSE(owner.objects.at(id));
    CHECK_FALSE(other.objects.at(id));
    CHECK(p.authority.CountStack(ana, stack.item) + p.authority.CountStack(ben, stack.item) == 3);
}

TEST_CASE("A guest's drop waits for a loaded cell and cannot reappear after pickup",
          "[drops][loose][req:general/once:R1]")
{
    Party p({}, {{plainMug, 1}});
    p.home.attached = false;
    Drop(p.guest, p.away, {plainMug, 1});
    p.Settle();
    CHECK(p.home.created == 0);
    REQUIRE(p.away.twins.size() == 1);
    const auto id = p.away.twins.begin()->first;
    SECTION("The guest takes it before the host arrives")
    {
        p.guest.Items().PickUp(id);
        p.Settle();
        p.home.attached = true;
        p.Settle();
        CHECK(p.home.created == 0);
        CHECK(p.away.bag.at(plainMug) == 1);
    }
    SECTION("The host arrives first")
    {
        p.home.attached = true;
        p.Settle();
        REQUIRE(p.home.created == 1);
        p.host.Items().PickUp(id);
        p.Settle();
        CHECK(p.home.bag.at(plainMug) == 1);
        CHECK_FALSE(p.away.objects.at(id));
    }
}

TEST_CASE("A host unable to make a guest's drop leaves the original available locally",
          "[drops][loose][req:general/once:R1]")
{
    Party p({}, {{plainMug, 1}});
    p.home.cannotMake = true;
    Drop(p.guest, p.away, {plainMug, 1});
    p.Settle();
    CHECK(p.home.created == 0);
    CHECK(p.away.twins.empty());
    CHECK(p.away.loose.contains(original));
    CHECK(p.away.releasedDrops == 1);
    // Local 40533 is free to pick this private reference up. The bag event reports the gain.
    p.away.loose.erase(original);
    p.away.bag.at(plainMug)++;
    p.guest.Items().StackChanged(mug);
    p.Settle();
    CHECK(p.authority.CountStack(ben, plainMug) == 1);
}

TEST_CASE("A drop crossing a party charge cannot mint an item on the floor", "[drops][loose][req:general/once:R1]")
{
    Party p({}, {{plainMug, 3}});
    p.authority.Charge(ben, mug, 2, {Operation::Personal});
    Drop(p.guest, p.away, {plainMug, 2});
    p.Settle();
    CHECK(p.home.created == 0);
    CHECK_FALSE(p.away.loose.contains(original));
    CHECK(p.authority.CountStack(ben, plainMug) == 1);
    CHECK(p.away.bag.at(plainMug) == 1);
}

TEST_CASE_METHOD(SaveGames, "The guest adopts a dropped reference already in the host image",
                 "[drops][loose][save-sync][req:features/items:R2]")
{
    const Quantity stack{Flask(), 1};
    homeBag.bag[stack.item] = 1;
    host.Items().Applied({stack.item, 1});
    Frame(3);
    Drop(host, homeBag, stack);
    Frame(6);
    REQUIRE(homeBag.twins.size() == 1);
    const auto id = homeBag.twins.begin()->first;
    const auto records = ReadRecords(SaveNow());
    REQUIRE(records);
    const auto& items = records->inventory.objects;
    const auto found = std::ranges::find(items, id, &LooseItem::object);
    REQUIRE(found != items.end());
    REQUIRE(found->drop);
    CHECK(found->drop->image == original.form);
    // The ESS carries the form number. Its handle belongs to the new process.
    const NativeDrop loaded{original.form, 5566};
    awayBag.loose[loaded] = {stack, inn};
    Arrive();
    Frame(4);
    CHECK(awayBag.created == 0);
    REQUIRE(awayBag.twins.at(id) == loaded);
    guest.Items().PickUp(id);
    Frame(6);
    CHECK(awayBag.pickups == std::vector{stack});
    CHECK_FALSE(homeBag.objects.at(id));
}
