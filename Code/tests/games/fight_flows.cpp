#include <array>
#include <fake/FakeJustice.h>
#include <fake/FightGames.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(FightGames,
                 "A guest's adjusted strike costs the host NPC health once and carries the selected stagger",
                 "[combat][melee-stagger][req:general/own-game-first:R3][req:general/once:R1][req:features/combat:R2]")
{
    guest.StrikeAt(guard, 32.5f, .75f);
    Frames(1);
    CHECK(guest.native.bars == std::vector{guard});
    CHECK(home.native.hits.empty());
    Frames();
    CHECK(home.native.hits == std::vector{Strike{second, guard, 32.5f, .75f, 1}});
    CHECK(home.native.health.at(guard.actor) == 147.5f);
    CHECK(home.native.retaliated == std::vector{second});
    CHECK(guest.native.hits.empty());
    auto hurt = Dressed(guard);
    hurt.state.health.current = home.native.health.at(guard.actor);
    host.Actors().Report(hurt);
    Frames(10);
    CHECK(guest.actors.actors.at(guard.actor).state.health.current == 147.5f);
    JoinThird();
    CHECK(other.actors.actors.at(guard.actor).state.health.current == 147.5f);
    CHECK(other.native.hits.empty());
    CHECK(other.native.bars.empty());
}

TEST_CASE_METHOD(FightGames, "A guest's arrow reaches both other games and only the host guard takes the hit",
                 "[combat][req:general/once:R2]")
{
    JoinThird();
    const SpellFlight arrow{.shooter = second,
                            .projectile = 0x106f0,
                            .cell = 0x124,
                            .weapon = 0x13985,
                            .ammo = 0x1397d,
                            .origin = {12, -50, 80},
                            .angles = {-1, .25f, .75f},
                            .power = 1,
                            .scale = 1};
    guest.magic.input->Post(arrow);
    Frames(9);
    CHECK(guest.magic.launches.empty());
    CHECK(home.magic.launches == std::vector{arrow});
    CHECK(other.magic.launches == std::vector{arrow});
    CHECK(home.native.hits.empty());

    // Skyrim reports contact separately on the shooter's game.
    REQUIRE(CombatCallbacks::Route(CombatSide::Here, CombatSide::NpcCopy, false) == HitRoute::Relay);
    CHECK(CombatCallbacks::Route(CombatSide::OtherPlayer, CombatSide::Npc, false) == HitRoute::Ignore);
    const WeaponContact contact{arrow.weapon};
    guest.native.input->Landed({second, guard, 18, .5f, 0, contact});
    Frames(8);
    REQUIRE(home.native.hits == std::vector{Strike{second, guard, 18, .5f, 1, contact}});
    CHECK(home.native.retaliated == std::vector{second});
    auto hurt = Dressed(guard);
    hurt.state.health.current = home.native.health.at(guard.actor);
    host.Actors().Report(hurt);
    Frames(10);
    for (const auto* side : {&guest, &other})
    {
        CHECK(side->native.hits.empty());
        CHECK(side->actors.actors.at(guard.actor).state.health.current == 162);
    }
}

TEST_CASE_METHOD(FightGames, "A blocked contact carries the attacker's weapon and OnHit flags exactly once",
                 "[combat][req:general/own-game-first:R3][req:general/once:R1]")
{
    guest.native.input->Landed({second, guard, 0, 0, 0, WeaponContact{0x1a234, 9}});
    Frames(10);
    CHECK(home.native.hits == std::vector{Strike{second, guard, 0, 0, 1, WeaponContact{0x1a234, 9}}});
    CHECK(home.native.retaliated.empty());
}

TEST_CASE_METHOD(FightGames, "A refused strike spends no friendly allowance and only the excess hit forces anger",
                 "[combat][req:general/own-game-first:R3]")
{
    home.native.tolerance = 1;
    home.native.invulnerable = true;
    guest.StrikeAt(guard, 10);
    Frames(7);
    home.native.invulnerable = false;
    guest.StrikeAt(guard, 10);
    Frames(7);
    guest.StrikeAt(guard, 10);
    Frames(7);
    CHECK(home.native.enemies.at(guard.actor).hostile);
    // The guard can fight the guest who earned its anger or the other player. Either fight settles it.
    const auto target = GENERATE(true, false) ? first : second;
    home.native.local[guard.actor] = {guard, 1, 77, target, {target}};
    Frames(7);
    CHECK(home.native.enemies.at(guard.actor).hostile);
    home.native.local.clear();
    Frames(7);
    CHECK_FALSE(home.native.enemies.at(guard.actor).hostile);
    home.native.tolerance.reset();
    guest.StrikeAt(guard, 10);
    Frames(7);
    CHECK(home.native.reactions == std::vector{HitReaction::None, HitReaction::Anger, HitReaction::Native});
    CHECK(home.native.health.at(guard.actor) == 150);
}

TEST_CASE_METHOD(
    FightGames, "Between players only the struck game takes the hit, with no retaliation",
    "[combat][friendly-fire][req:party/between-players:R1][req:party/between-players:R3][req:general/once:R1]"
    "[req:general/own-game-first:R3]")
{
    JoinThird();
    if (GENERATE(false, true))
    {
        const auto difficulty = GENERATE(0u, 1u, 2u, 3u, 4u, 5u);
        host.Tools().ChooseDifficulty(difficulty);
        Frames();
        for (auto* player : {&home, &guest, &other})
            REQUIRE(player->game.Tools().Difficulty() == difficulty);
    }
    REQUIRE(CombatCallbacks::Route(CombatSide::Here, CombatSide::OtherPlayer, false) == HitRoute::Relay);
    CHECK(CombatCallbacks::Route(CombatSide::OtherPlayer, CombatSide::Here, false) == HitRoute::Ignore);
    guest.StrikeAt(first, 17);
    home.StrikeAt(second, 19);
    guest.StrikeAt(third, 21);
    Frames(8);
    CHECK(home.native.hits == std::vector{Strike{second, first, 17, 0, 1}});
    CHECK(guest.native.hits == std::vector{Strike{first, second, 19, 0, 1}});
    CHECK(other.native.hits == std::vector{Strike{second, third, 21, 0, 2}});
    for (auto* player : {&home, &guest, &other})
    {
        CHECK(player->native.retaliated.empty());
        CHECK_FALSE(player->game.InCombat());
        player->actors.player = Dressed(player->body);
        player->actors.player->state.health.current = player->native.health.at(player->body.actor);
    }
    Frames(12);
    CHECK(guest.actors.actors.at(first.actor).state.health.current == 163);
    CHECK(home.actors.actors.at(second.actor).state.health.current == 161);
    CHECK(home.actors.actors.at(third.actor).state.health.current == 159);
    CHECK(guest.actors.actors.at(third.actor).state.health.current == 159);
}

TEST_CASE_METHOD(FightGames, "An explosion and a reflection each cost health once when both games see the damage",
                 "[combat][friendly-fire][req:party/between-players:R1][req:general/once:R1]")
{
    const bool reflected = GENERATE(false, true);
    const Strike damage{second, first, reflected ? 5.f : 2.f};
    const auto deal = [&](Fighter& side, CombatSide attacker, CombatSide victim) {
        switch (CombatCallbacks::Route(attacker, victim, false, reflected))
        {
        case HitRoute::Native:
            side.native.Apply(damage, HitReaction::None);
            break;
        case HitRoute::Relay:
            side.native.input->Landed(damage);
            break;
        case HitRoute::Ignore:
            break;
        }
    };
    deal(guest, CombatSide::Here, CombatSide::OtherPlayer);
    deal(home, CombatSide::OtherPlayer, CombatSide::Here);
    CHECK(home.native.hits.size() == (reflected ? 1 : 0));
    Frames(14);
    REQUIRE(home.native.hits.size() == 1);
    CHECK(home.native.health.at(first.actor) == 180.f - damage.damage);
    CHECK(guest.native.hits.empty());
}

TEST_CASE_METHOD(FightGames, "A bash staggers only the struck player once without taking health",
                 "[combat][friendly-fire][melee-stagger][req:party/between-players:R1][req:general/once:R1]")
{
    JoinThird();
    const auto direction = GENERATE(0, 1, 2);
    auto& attacker = direction == 0 ? home : guest;
    auto& victim = direction == 0 ? guest : direction == 1 ? home : other;
    attacker.StrikeAt(victim.body, 0, .75f);
    Frames(14);
    CHECK(victim.native.hits == std::vector{Strike{attacker.body, victim.body, 0, .75f, 1}});
    CHECK(victim.native.health.at(victim.body.actor) == 180);
    for (const auto* side : {&home, &guest, &other})
        if (side != &victim)
            CHECK(side->native.hits.empty());
}

TEST_CASE_METHOD(FightGames, "A guest kills another guest and all three games name the killer while the victim watches",
                 "[death][friendly-fire][req:features/death:R1][req:party/between-players:R3]")
{
    JoinThird();
    guest.actors.player = Dressed(second);
    guest.actors.player->looks.name = "Lydia";
    other.actors.player = Dressed(third);
    other.actors.player->looks.name = "Aela";
    Frames(10);
    for (auto* side : {&home, &guest, &other})
        static_cast<void>(side->game.Tools().DrainChat());

    guest.StrikeAt(third, 180);
    Frames();
    REQUIRE(other.native.hits == std::vector{Strike{second, third, 180, 0, 1}});
    REQUIRE(other.native.health.at(third.actor) == 0);
    other.life.Die(other.native.hits.front().attacker);
    Frames(12);
    CHECK_FALSE(host.PlayingCharacter(cy)->alive);
    CHECK(other.life.watching);
    CHECK(other.life.reloadHeld);
    CHECK(home.actors.actors.at(third.actor).state.dead);
    CHECK(guest.actors.actors.at(third.actor).state.dead);
    for (auto* side : {&home, &guest, &other})
    {
        CHECK(side->game.Tools().DrainChat() == std::vector<ChatLine>{{{}, {}, "Aela was killed by Lydia.", true, true}});
        CHECK(side->native.awards.empty());
    }
}

TEST_CASE_METHOD(FightGames, "A host group can target the guest while attacking somebody else and survives a copy warp",
                 "[combat][compass][copy-combat][req:features/combat:R2][req:party/the-partys:R7]"
                 "[req:general/same-on-every-game:R1]")
{
    auto& wolf = home.native.local[guard.actor];
    wolf = {guard, 1, 0, first, {first}};
    Frames();
    CHECK_FALSE(guest.native.Dot(guard, second));
    CHECK(guest.game.InCombat());
    CHECK_FALSE(guest.game.InCombat(ben));
    wolf.enemies.push_back(second);
    auto hurt = Dressed(guard);
    hurt.state.health.current = 92;
    host.Actors().Report(hurt);
    Frames();
    CHECK(guest.actors.actors.at(guard.actor).state.health.current == 92);
    CHECK(guest.native.Dot(guard, second));
    CHECK(guest.native.copies.at(guard.actor).target == first);
    CHECK(guest.game.InCombat(ben));
    const auto writes = guest.native.presentations.at(guard.actor);
    Frames(20);
    CHECK(guest.native.presentations.at(guard.actor) == writes);
    guest.native.copies.erase(guard.actor);
    guest.native.input->Stopped(guard);
    Frames();
    CHECK(guest.native.Dot(guard, second));
    JoinThird();
    CHECK(other.native.copies.at(guard.actor) == wolf);
    CHECK(other.actors.actors.at(guard.actor).state.health.current == 92);
    CHECK(other.game.InCombat());
    CHECK_FALSE(other.game.InCombat(cy));
    home.native.local.clear();
    Frames();
    CHECK_FALSE(guest.native.Dot(guard, second));
    CHECK_FALSE(host.InCombat());
    CHECK_FALSE(other.game.InCombat());
}

TEST_CASE_METHOD(FightGames, "A busy combat group retries briefly and a later change wakes it again",
                 "[combat][copy-combat][req:features/combat:R2]")
{
    guest.native.busy = true;
    home.native.local[guard.actor] = {guard, 1, 81, second, {second}};
    Frames(30);
    const auto attempts = guest.native.presentations.at(guard.actor);
    CHECK(attempts > 1);
    Frames(20);
    CHECK(guest.native.presentations.at(guard.actor) == attempts);
    CHECK(guest.game.LostCombatWork().groups == 1);
    guest.native.busy = false;
    home.native.local[guard.actor].state = 2;
    Frames();
    CHECK(guest.native.copies.at(guard.actor).state == 2);
}

TEST_CASE_METHOD(FightGames, "A distant player's own fight blocks the party until that player dies",
                 "[combat][copy-combat][req:party/the-partys:R7]")
{
    guest.native.local[second.actor] = {second, 2, 78, guard, {guard}};
    Frames(6);
    CHECK(host.InCombat());
    CHECK(host.InCombat(ben));
    CHECK_FALSE(host.InCombat(ana));
    CHECK(home.native.copies.at(second.actor).state == 2);
    host.SetPlayer(ben, {second, false});
    Frames();
    CHECK_FALSE(host.InCombat());
    CHECK_FALSE(guest.game.InCombat());
}

TEST_CASE_METHOD(FightGames, "A far guest can pull a guard off the host by doing more real damage",
                 "[party-aggro][combat][req:features/combat:R1][req:party/which-player:R2][req:party/which-player:R3]")
{
    home.native.local[guard.actor] = {guard, 1, 17, first, {first, second}};
    home.native.input->LostHealth(guard, first, 10);
    guest.StrikeAt(guard, 25);
    Frames(7);
    std::array candidates{Candidate{first, 1, true, false, 20}, Candidate{second, 1800, true, false, 20}};
    const auto select = [&](ActorLife aCurrent) {
        const auto& enemy = home.native.enemies.at(guard.actor);
        REQUIRE(enemy.hostile);
        return CombatCallbacks::Select(enemy, aCurrent, first, candidates, home.native.tick);
    };
    CHECK(select(first) == second);
    candidates[1].invisible = true;
    CHECK(select(second) == first);
    candidates[0].invisible = true;
    CHECK(select(first) == ActorLife{});
    candidates[1].invisible = false;
    CHECK(select({}) == second);
    candidates[0].invisible = false;
    home.native.input->LostHealth(guard, first, 50);
    Frames();
    CHECK(select(second) == first);
    CHECK(guest.native.enemies.empty());
    host.Actors().RetireNpc(guard);
    Frames();
    CHECK_FALSE(home.native.enemies.contains(guard.actor));
}

TEST_CASE_METHOD(FightGames, "Unavailable references delay one hit, never carry another onto a replacement life",
                 "[combat][req:general/once:R3][req:general/once:R4]")
{
    home.native.missing = true;
    guest.StrikeAt(guard, 7);
    Frames();
    CHECK(home.native.hits.empty());
    home.native.missing = false;
    Frames();
    REQUIRE(home.native.hits.size() == 1);
    home.native.missing = true;
    guest.StrikeAt(guard, 13);
    Frames();
    host.Actors().RetireNpc(guard);
    host.Actors().Report(Dressed({guard.actor, LifeId{43}}));
    Frames();
    home.native.missing = false;
    Frames();
    CHECK(home.native.hits.size() == 1);
}

TEST_CASE_METHOD(FightGames, "A returning guest with a new life on the same actor starts again at strike one",
                 "[combat][req:general/once:R3][req:general/once:R4]")
{
    guest.StrikeAt(guard, 7);
    guest.StrikeAt(guard, 8);
    Frames();
    REQUIRE(home.native.hits.size() == 2);
    host.Leave(ben);
    guests.clear();
    Frames();
    const ActorLife fresh{second.actor, LifeId{76}};
    Fighter back(cy, fresh);
    REQUIRE(host.Join(cy, {fresh}));
    guests.push_back(&back);
    back.game.Actors().Report(Dressed(fresh));
    Frames(12);
    back.StrikeAt(guard, 17);
    Frames();
    REQUIRE(home.native.hits.size() == 3);
    CHECK(home.native.hits.back() == Strike{fresh, guard, 17, 0, 1});
}

TEST_CASE_METHOD(FightGames, "A missing target expires once and late readiness cannot apply the old hit",
                 "[combat][req:general/once:R4]")
{
    home.native.missing = true;
    guest.StrikeAt(guard, 7);
    Frames(30);
    home.native.missing = false;
    Frames();
    CHECK(home.native.hits.empty());
    CHECK(host.LostCombatWork().strikes == 1);
    guest.StrikeAt(guard, 8);
    Frames();
    REQUIRE(home.native.hits.size() == 1);
    CHECK(home.native.hits.front().damage == 8);
}

TEST_CASE_METHOD(FightGames, "A late hit from a released world cannot damage the next one",
                 "[combat][req:general/once:R4]")
{
    const auto old = guest.native.input;
    REQUIRE(guest.game.ReleaseWorld());
    old->Landed({second, guard, 24});
    Frames();
    CHECK(home.native.hits.empty());
}

TEST_CASE_METHOD(FightGames, "Only a confirmed host NPC kill awards the guest, once even if the copy is rebuilding",
                 "[combat][req:party/each-players-own:R5][req:general/once:R1][req:party/who-the-player-is:R5]")
{
    guest.StrikeAt(guard, 30);
    Frames();
    REQUIRE(home.native.health.at(guard.actor) == 150);
    CHECK(guest.native.bars == std::vector{guard});
    auto hurt = Dressed(guard);
    hurt.state.health.current = home.native.health.at(guard.actor);
    host.Actors().Report(hurt);
    Frames();
    CHECK(guest.actors.actors.at(guard.actor).state.health.current == 150);
    guest.StrikeAt(guard, 200);
    Frames();
    CHECK(guest.native.awards.empty());
    REQUIRE(home.native.hits.size() == 2);
    const auto& hit = home.native.hits.back();
    CHECK(hit.attacker == second);
    // The protected check accepts a guest as player. Credit still belongs to the actual hitter.
    REQUIRE(CombatCallbacks::PlayerFinisher(CombatSide::OtherPlayer, CombatSide::Npc, false));
    CHECK_FALSE(CombatCallbacks::PlayerFinisher(CombatSide::World, CombatSide::Npc, false));
    auto dead = Dressed(guard);
    dead.state.dead = true;
    dead.state.health.current = 0;
    guest.native.missing = true;
    home.native.input->Killed({hit.attacker, hit.victim});
    home.native.input->Killed({hit.attacker, hit.victim});
    home.native.input->Killed({hit.attacker, first});
    host.Actors().Report(dead);
    Frames();
    CHECK(guest.native.awards.empty());
    guest.native.missing = false;
    Frames();
    CHECK(guest.native.falls == std::vector{guard});
    // The engine can recheck a protected victim on a later task with a null killer.
    Frames(5);
    CHECK(guest.native.CanFinish(guard));
    CHECK_FALSE(guest.native.CanFinish(ActorLife{guard.actor, LifeId{11}}));
    CHECK(guest.native.awards == std::vector{guard});
    CHECK(home.native.awards.empty());
    JoinThird();
    CHECK(other.native.awards.empty());
}

TEST_CASE_METHOD(FightGames, "An unconfirmed kill or an unavailable corpse cannot pay late",
                 "[combat][req:party/each-players-own:R5][req:general/once:R1]")
{
    const bool confirmed = GENERATE(false, true);
    home.native.input->Killed({second, guard});
    guest.native.missing = true;
    auto dead = Dressed(guard);
    dead.state.dead = true;
    dead.state.health.current = 0;
    if (confirmed)
        host.Actors().Report(dead);
    Frames(115);
    guest.native.missing = false;
    if (!confirmed)
        host.Actors().Report(dead);
    Frames();
    CHECK(guest.native.awards.empty());
    CHECK(guest.native.falls.empty());
    CHECK((confirmed ? guest.game : host).LostCombatWork().credits == 1);
}

TEST_CASE_METHOD(FightGames, "A player flagged in combat without a group shows the actual attackers on its copy",
                 "[combat][copy-combat][req:features/combat:E6]")
{
    home.native.local[first.actor] = {first, 1};
    home.native.local[guard.actor] = {guard, 1, 10, second, {second, first}};
    Frames(7);
    const auto& player = guest.native.copies.at(first.actor);
    REQUIRE(player.group);
    CHECK(player.enemies == std::vector{guard});
    CHECK_FALSE(guest.native.Dot(first, second));
    constexpr ActorLife wolf{SubjectId{0x7334}, LifeId{8}};
    host.Actors().Report(Dressed(wolf));
    Frames(12);
    home.native.local[wolf.actor] = {wolf, 1, 11, first, {first}};
    Frames();
    REQUIRE(player.enemies.size() == 2);
    CHECK(std::ranges::find(player.enemies, guard) != player.enemies.end());
    CHECK(std::ranges::find(player.enemies, wolf) != player.enemies.end());
    home.native.local.erase(wolf.actor);
    home.native.local[first.actor] = {first};
    home.native.local[guard.actor].enemies = {second};
    Frames(7);
    CHECK_FALSE(player.group);
    CHECK(player.enemies.empty());
}

TEST_CASE_METHOD(FightGames, "Player kills never pay, even when the host also receives a native kill event",
                 "[combat][friendly-fire][req:party/between-players:R3]")
{
    JoinThird();
    const auto credit = [&](ActorLife aTarget) {
        const auto kind = guest.actors.created.at(aTarget.actor);
        const auto side = kind == CopyKind::Player ? CombatSide::OtherPlayer : CombatSide::NpcCopy;
        return CombatCallbacks::AttackCredit(CombatSide::Here, side);
    };
    CHECK_FALSE(credit(first));
    CHECK_FALSE(credit(third));
    CHECK(credit(guard));
    guest.StrikeAt(third, 200);
    Frames(6);
    REQUIRE(other.native.health.at(third.actor) <= 0);
    home.native.input->Killed({second, third});
    other.actors.player = Dressed(third);
    other.life.Die(second);
    Frames(12);
    REQUIRE(guest.actors.actors.at(third.actor).state.dead);
    for (const auto* player : {&home, &guest, &other})
    {
        CHECK(player->native.awards.empty());
        CHECK(player->native.retaliated.empty());
        CHECK(player->game.LostCombatWork().credits == 0);
    }
}

TEST_CASE_METHOD(FightGames, "Two host enemies share one guest group, including inactive compass targets",
                 "[combat][compass][copy-combat][req:features/combat:R2]")
{
    constexpr ActorLife wolf{SubjectId{0x7334}, LifeId{8}};
    host.Actors().Report(Dressed(wolf));
    Frames(12);
    for (const auto body : {guard, wolf})
        home.native.local[body.actor] = {body, 1, 41, first, {first}};
    Frames();
    REQUIRE_FALSE(guest.game.InCombat(ben));
    for (const auto body : {guard, wolf})
    {
        auto& fight = home.native.local.at(body.actor);
        fight.enemies.push_back(second);
        fight.state = 0; // An inactive controller can still keep the group and its list.
    }
    Frames();
    CHECK(guest.native.groups.at(guard.actor) == guest.native.groups.at(wolf.actor));
    CHECK(guest.native.groupStarts == 1);
    CHECK(guest.native.groupJoins == 1);
    for (const auto body : {guard, wolf})
    {
        CHECK(guest.native.Dot(body, second));
        CHECK(guest.native.copies.at(body.actor).state == 0);
    }
    CHECK(guest.game.InCombat(ben));
    home.native.local.clear();
    Frames();
    CHECK_FALSE(guest.game.InCombat(ben));
    CHECK(guest.native.groups.empty());
    CHECK_FALSE(guest.native.Dot(guard, second));
}

TEST_CASE_METHOD(FightGames, "A player's own group fights, searches and stays active after the foe unloads",
                 "[combat][copy-combat][req:features/combat:R2][req:party/the-partys:R7]")
{
    auto& fight = home.native.local[first.actor];
    fight = {first, 1, 18, guard, {guard}};
    Frames();
    const auto& copy = guest.native.copies.at(first.actor);
    CHECK(copy.state == 1);
    CHECK(copy.enemies == std::vector{guard});
    CHECK_FALSE(guest.game.InCombat(ben));
    fight.state = 2;
    Frames();
    CHECK(copy.state == 2);
    fight = {first, 1};
    host.Actors().RetireNpc(guard);
    Frames();
    CHECK(copy.state == 1);
    CHECK(copy.group);
    CHECK(copy.enemies.empty());
    CHECK(guest.game.InCombat(ana));
    home.native.local.clear();
    Frames();
    CHECK(copy.state == 0);
    CHECK_FALSE(copy.group);
    CHECK_FALSE(guest.game.InCombat());
}

TEST_CASE_METHOD(FightGames, "The active host target follows greater damage in either direction",
                 "[combat][party-aggro][req:features/combat:R1]")
{
    const bool guestFirst = GENERATE(true, false);
    const auto initial = guestFirst ? second : first;
    const auto winner = guestFirst ? first : second;
    home.native.local[guard.actor] = {guard, 1, 17, initial, {first, second}};
    home.native.input->LostHealth(guard, initial, 10);
    Frames();
    if (winner == second)
        guest.StrikeAt(guard, 40);
    else
        home.native.input->LostHealth(guard, first, 40);
    Frames();
    const std::array options{Candidate{initial, 10, true, false, 100}, Candidate{winner, 1800, true, false, 100}};
    REQUIRE(home.native.Select(guard, options) == winner);
    Frames();
    CHECK(guest.native.copies.at(guard.actor).target == winner);
    home.native.input->LostHealth(guard, initial, 31);
    Frames();
    CHECK(home.native.Select(guard, options) == winner);
    CHECK(guest.native.enemies.empty());
}

TEST_CASE_METHOD(FightGames, "An NPC that loses both players goes on with the guest in its sight when the host dies",
                 "[combat][party-aggro][lost-in-sight][req:features/combat:R1][req:party/the-partys:R7]")
{
    home.native.local[guard.actor] = {guard, 1, 17, first, {first, second}};
    Frames();
    // Measured in the inn: both lost, in plain sight, stealth points near 98.
    const std::array both{Candidate{first, 100, false, true, 1, 98.4f, false, false, true},
                          Candidate{second, 129, false, true, 1, 98.7f, false, false, true}};
    REQUIRE(home.native.Select(guard, both) == first);
    home.actors.player = Dressed(first);
    home.life.Die();
    Frames();
    const auto left = std::span{both}.last(1);
    // The group lists the dead host until its next update (44703), so Skyrim can pick him once more.
    CHECK(home.native.Select(guard, left) == first);
    Frames();
    CHECK(guest.game.InCombat(ben));
    std::erase(home.native.local.at(guard.actor).enemies, first);
    CHECK(home.native.Select(guard, left) == second);
    Frames();
    CHECK(guest.native.copies.at(guard.actor).target == second);
    CHECK(guest.game.InCombat(ben));
}

TEST_CASE_METHOD(FightGames, "A guard sent after the guest can turn on the nearer host and lose it on death",
                 "[combat][party-aggro][req:features/combat:R1][req:features/combat:R2][req:party/which-player:R4]")
{
    home.native.local[guard.actor] = {guard, 1, 17, second, {second}};
    Frames();
    const std::array options{Candidate{first, 150, true, false, 100, 40}, Candidate{second, 2000, true, false, 100}};
    REQUIRE(home.native.Select(guard, options) == first);
    Frames();
    CHECK(guest.native.copies.at(guard.actor).target == first);
    CHECK_FALSE(home.native.local.contains(second.actor));
    home.native.local.at(guard.actor) = {guard, 1, 17, first, {first}};
    home.actors.player = Dressed(first);
    home.life.Die();
    Frames();
    CHECK(home.native.Select(guard, std::span{options}.last(1)) == second);
    Frames();
    CHECK(guest.native.copies.at(guard.actor).target == second);
    CHECK(guest.game.InCombat(ben));
    CHECK_FALSE(home.native.local.contains(second.actor));
    CHECK(guest.native.enemies.empty());
    home.native.local.clear();
    Frames();
    CHECK(guest.native.copies.at(guard.actor).state == 0);
    CHECK_FALSE(guest.game.InCombat(ben));
}

TEST_CASE_METHOD(FightGames, "Damage and selection retire on death, combat end, departure and shutdown",
                 "[combat][party-aggro][req:features/combat:R1]")
{
    home.native.local[guard.actor] = {guard, 1, 5, second, {second}};
    guest.StrikeAt(guard, 5);
    Frames(8);
    REQUIRE(home.native.enemies.at(guard.actor).injuries.size() == 1);
    REQUIRE(home.native.enemies.at(guard.actor).injuries.front().player == second);
    REQUIRE(guest.native.enemies.empty());
    SECTION("NPC death")
    {
        auto corpse = Dressed(guard);
        corpse.state.dead = true;
        corpse.state.health.current = 0;
        host.Actors().Report(corpse);
        Frames();
        CHECK(home.native.enemies.empty());
    }
    SECTION("the fight ends after the hit grace period")
    {
        home.native.local.clear();
        Frames();
        now += 3100;
        Frames();
        CHECK(home.native.enemies.empty());
    }
    SECTION("player departure")
    {
        guests.clear();
        host.Leave(ben);
        Frames();
        CHECK((home.native.enemies.empty() || home.native.enemies.at(guard.actor).injuries.empty()));
    }
    SECTION("host shutdown")
    {
        REQUIRE(host.ReleaseWorld());
        CHECK_FALSE(home.native.input);
        CHECK(home.native.enemies.empty());
    }
}

TEST_CASE_METHOD(CrimeGames, "A crime victim, angry witness or answering guard pursues the nearer known guest",
                 "[combat][party-aggro][crime][req:features/combat:R1]")
{
    const auto reason = GENERATE(0, 1, 2);
    REQUIRE_FALSE(CrimeCallbacks::Grudge(false, false, false, false));
    REQUIRE(CrimeCallbacks::Grudge(false, reason == 0, reason == 1, reason == 2));
    // Skyrim initially put the crime on its player. The guest is known with stealth points left.
    home.combat.local[guard.actor] = {guard, 1, 9, first, {first}};
    Frame();
    const std::array options{Candidate{first, 2000, true, false, 100}, Candidate{second, 150, true, false, 100, 40}};
    REQUIRE(home.combat.Select(guard, options) == second);
    Frame();
    CHECK(guest.combat.copies.at(guard.actor).target == second);
    CHECK(guest.combat.Dot(guard, second));
}

TEST_CASE("A guest's fine clears a guard's hostility even before its controller finishes stopping",
          "[combat][party-aggro][crime][req:features/crime:R2][req:features/combat:R1]")
{
    CrimeGames games({{goldStack, 5}});
    games.Join();
    auto& home = games.home;
    home.law.Report(5);
    home.menu.onSay = [&](const LineCause& aCause) {
        REQUIRE(aCause.player == ben);
        home.law.input->Paid({5, {guard}});
        home.law.Write({});
    };
    games.Arrest();
    home.combat.local[guard.actor] = {guard, 1, 9, second, {second}};
    games.Frame();
    REQUIRE(home.combat.enemies.at(guard.actor).hostile);
    games.guest.Pick();
    games.other.Pick();
    games.Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(home.combat.enemies.empty());
    home.combat.local.clear();
    games.Frame();
    CHECK_FALSE(games.host.InCombat());
    CHECK_FALSE(games.guest.combat.Dot(guard, second));
}
