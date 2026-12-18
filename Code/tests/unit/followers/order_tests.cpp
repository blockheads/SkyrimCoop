#include <array>
#include <catch2/catch.hpp>
#include <followers/rules/Orders.h>
#include <join/rules/Arrival.h>

using namespace Coop;

namespace
{
constexpr ActorLife host{SubjectId{81}, LifeId{2}};
constexpr ActorLife guest{SubjectId{82}, LifeId{3}};
constexpr ActorLife dog{SubjectId{0x80000000ff002222}, LifeId{4}};
constexpr CharacterId guestId{99};

Companion Dog()
{
    Companion actor{{0xff002222, 0x109487, 7}, dog};
    actor.teammate = true;
    actor.package = 31;
    return actor;
}
} // namespace

TEST_CASE("A follower's first choice is a character, never its former seat", "[followers]")
{
    std::array party{Leader{PlayerId{1}, CharacterId{80}, host, true, 1},
                     Leader{PlayerId{2}, guestId, guest, true, 2},
                     Leader{PlayerId{3}, CharacterId{30}, {SubjectId{83}, LifeId{1}}, true, 3}};
    const auto pick = [&] { return FollowWhom(party, guestId, PlayerId{1}, {}); };
    CHECK(pick() == &party[1]);
    party[1].character = CharacterId{22};
    CHECK(pick() == &party[0]);
    party[0].alive = false;
    party[1].place.place.x = 30.f;
    CHECK(pick() == &party[2]);
    party[2].handle = 0;
    CHECK(pick() == &party[1]);
    party[1].alive = false;
    CHECK_FALSE(pick());
    party[2].character = guestId;
    party[2].handle = 55;
    CHECK(pick() == &party[2]);
}

TEST_CASE("A fallback follower compares exterior neighbours across cells but not across worlds",
          "[followers][req:features/followers:R2]")
{
    const Destination origin{1, {SubjectId{10}}};
    std::array party{Leader{PlayerId{1}, CharacterId{80}, host, false, 1},
                     Leader{PlayerId{2}, CharacterId{20}, guest, true, 2, false, {2, {SubjectId{10}}}},
                     Leader{PlayerId{3}, CharacterId{30}, {SubjectId{83}, LifeId{1}}, true, 3, false,
                            {1, {SubjectId{11}, 20.f}}}};
    const auto pick = [&] { return FollowWhom(party, guestId, PlayerId{1}, origin); };
    CHECK(pick() == &party[2]);
    party[1].place = {1, {SubjectId{12}, -20.f}};
    CHECK(pick() == &party[1]); // Equal distances keep roster order.
    party[1].place.place.z = 5.f;
    CHECK(pick() == &party[2]);
}

TEST_CASE("A story Follow has no host claim and holds a tie until the selected life is unavailable",
          "[followers][req:party/which-player:R1][req:party/which-player:R4]")
{
    std::array party{Leader{PlayerId{1}, CharacterId{80}, host, true, 1},
                     Leader{PlayerId{2}, guestId, guest, true, 2}};
    party[0].place.place.x = 30.f;
    CHECK(SeekPlayer(party, {}, {}) == &party[1]);
    party[1].place.place.x = -30.f;
    CHECK(SeekPlayer(party, guest, {}) == &party[1]);
    party[1].handle = 0;
    CHECK(SeekPlayer(party, guest, {}) == &party[0]);
    party[0].alive = false;
    CHECK_FALSE(SeekPlayer(party, host, {}));
    auto npc = Dog();
    npc.active = true;
    CHECK_FALSE(StoryFollow(npc, 31));
    npc.teammate = false;
    CHECK(StoryFollow(npc, 31));
    CHECK_FALSE(StoryFollow(npc, 32));
    npc.commanded = true;
    CHECK_FALSE(StoryFollow(npc, 31));
}

TEST_CASE("Only a confirmed order by the picker changes the claim", "[followers]")
{
    const std::array party{Leader{PlayerId{2}, guestId, guest, true, 2}};
    auto npc = Dog();
    FollowerEvent order{npc.ref.form, 7, FollowerWrite::Recruit, {{}, dog, PlayerId{2}, guest}};
    CHECK(FollowOrder(order, npc, party) == guestId);
    order.write = FollowerWrite::Wait;
    CHECK(FollowOrder(order, npc, party) == CharacterId{});
    order.write = FollowerWrite::Follow;
    CHECK(FollowOrder(order, npc, party) == guestId);
    order.cause.judging = true;
    CHECK(FollowOrder(order, npc, party) == CharacterId{});
    order.cause.judging = false;
    npc.ref.handle = 8;
    CHECK(FollowOrder(order, npc, party) == CharacterId{});
    npc.ref.handle = 7;
    order.cause.character.life = LifeId{1};
    CHECK(FollowOrder(order, npc, party) == CharacterId{});
}

TEST_CASE("Reset only a stale player follow, including an observed custom procedure", "[followers]")
{
    auto actor = Dog();
    const auto reset = [&] { return RestartFollow(actor, 31, 99); };
    CHECK(reset());
    CHECK_FALSE(RestartFollow(actor, 50, 99));
    actor.target = 99;
    CHECK_FALSE(reset());
    actor.target = 88;
    actor.combat = true;
    CHECK_FALSE(reset());
    actor.combat = false;
    actor.favor = true;
    CHECK_FALSE(reset());
    actor.favor = false;
    actor.waiting = true;
    CHECK_FALSE(reset());
    actor.waiting = false;
    actor.commanded = true;
    CHECK_FALSE(IsFollower(actor));
    actor.commanded = false;
    actor.teammate = false;
    CHECK_FALSE(IsFollower(actor));
}

TEST_CASE("A follower following Skyrim's player proves its package when its start went unseen", "[followers]")
{
    auto actor = Dog();
    actor.package = 0x5c84b;
    actor.target = 14;
    CHECK(ProvenFollow(actor, 0, 14) == 0x5c84b);
    CHECK(ProvenFollow(actor, 31, 14) == 31);
    CHECK(ProvenFollow(actor, 0, 0) == 0);
    actor.target = 0;
    CHECK(ProvenFollow(actor, 0, 14) == 0);
    actor.target = 88;
    CHECK(ProvenFollow(actor, 0, 14) == 0);
    actor.target = 14;
    actor.teammate = false;
    CHECK(ProvenFollow(actor, 0, 14) == 0);
}

TEST_CASE("Party arrival leaves a waiting, already landed or ridden companion alone", "[followers][travel]")
{
    auto actor = Dog();
    const Destination here{0, {SubjectId{10}}};
    CHECK(BringAlong(actor, false, here));
    actor.place = here;
    CHECK_FALSE(BringAlong(actor, false, here));
    actor.place.place.x = 3000.f;
    actor.waiting = true;
    CHECK_FALSE(BringAlong(actor, false, here));
    actor.mount = true;
    CHECK_FALSE(BringAlong(actor, true, here));
    actor.owned = true;
    CHECK(BringAlong(actor, true, here));
    actor.ridden = true;
    CHECK_FALSE(BringAlong(actor, true, here));
}

TEST_CASE("Host preferences stay with the save and refer to real characters", "[followers][join]")
{
    WorldSave save;
    save.story = StoryId{2};
    save.key = {WorldId{1}, ActionId{1}};
    save.characters.push_back({guestId, guest});
    save.followers.push_back({0xff001010, 0x109487, guestId});
    save.horses.push_back({0x123, 0x456, guestId});
    REQUIRE(ValidSave(save));
    const auto image = ForGuest(save, save.characters.front(), save.key);
    CHECK(image.followers.empty());
    CHECK(image.horses.empty());
    save.followers.push_back(save.followers.front());
    CHECK_FALSE(ValidSave(save));
    save.followers.pop_back();
    save.horses.front().character = CharacterId{7};
    save.followers.push_back({0xff001010, 0x109487, CharacterId{7}});
    CHECK(ValidSave(save));
    save.horses.front().form = 0x14;
    CHECK_FALSE(ValidSave(save));
}

TEST_CASE("Arrival slots rotate with the leader and can cross an exterior cell boundary", "[followers][travel]")
{
    Destination road{5, {SubjectId{14}, 8000, 4100, 60}};
    const auto first = CompanionSpot(road, 0);
    CHECK(first.place.x == 8000);
    CHECK(first.place.y == 3940);
    CHECK(first.space == road.space);
    CHECK(CompanionSpot(road, 1).place.x < first.place.x);
    CHECK(CompanionSpot(road, 2).place.x > first.place.x);
    CHECK(CompanionSpot(road, 3).place.y < first.place.y);
    road.place.yaw = 1.5707963f;
    CHECK(CompanionSpot(road, 0).place.x == Approx(7840));
}

TEST_CASE("A stale procedure gets two retries and a settled follower can idle forever", "[followers]")
{
    auto actor = Dog();
    actor.follow = true;
    auto step = NextFollow(actor, 0, 123, true, {}, 0);
    REQUIRE(step.restart);
    CHECK_FALSE(NextFollow(actor, 0, 123, false, step.retry, 999).restart);
    for (const auto now : {1000u, 2000u})
    {
        step = NextFollow(actor, 0, 123, false, step.retry, now);
        REQUIRE(step.restart);
    }
    CHECK_FALSE(NextFollow(actor, 0, 123, false, step.retry, 30000).restart);
    step = NextFollow(actor, 0, 124, true, step.retry, 31000);
    REQUIRE(step.restart);
    actor.target = 124;
    step = NextFollow(actor, 0, 124, false, step.retry, 31500);
    CHECK_FALSE(step.restart);
    actor.target = 0;
    CHECK_FALSE(NextFollow(actor, 0, 124, false, step.retry, 63000).restart);
}
