#include <fake/PairGames.h>
#include <thread>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(PairGames, "A deferred kill move keeps the input-frame wind-up until the grant reaches that swing",
                 "[combat][kill-move][pair-hold][req:features/kill-moves:R2]")
{
    const auto attack = Swing();
    const auto kills = guest.Input();
    CHECK_FALSE(guest.Pick(attack, PairSource::Replay));
    CHECK_FALSE(guest.Pick(attack, PairSource::Granted));
    REQUIRE(guest.Pick(attack));
    CHECK(guest.native.swings == std::vector{attack});
    CHECK(guest.native.calls.empty());
    CHECK(home.native.calls.empty());
    Frame(2);
    REQUIRE(guest.native.calls.size() == 1);
    const auto& start = guest.native.calls.front();
    CHECK(start.type == 2);
    CHECK(start.flag);
    CHECK(start.action == attack.selection.action);
    CHECK(start.idle == attack.selection.idle);
    CHECK(start.lead == attack.selection.lead);
    CHECK(start.partner == attack.selection.partner);
    CHECK(start.source == PairSource::Granted);
    CHECK(guest.native.At(second).random == attack.selection.random);
    CHECK(guest.native.At(guard).clipDeath);
    CHECK(guest.Input()->Protected(guard));
    CHECK(observer.native.calls.empty());
    Frame(5);
    for (auto* game : {&home, &observer})
    {
        REQUIRE(game->native.calls.size() == 1);
        CHECK(game->native.calls.front().source == PairSource::Replay);
        CHECK(game->native.swings.empty());
        CHECK(game->native.At(second).place == guest.native.At(second).place);
        CHECK(game->native.At(guard).place == guest.native.At(guard).place);
        REQUIRE(game->native.At(guard).instance);
        CHECK(game->native.At(guard).instance == game->native.At(second).instance);
        CHECK_FALSE(game->native.At(guard).clipDeath);
    }
    kills->Ended(guest.Active());
    Frame(7);
    CHECK_FALSE(kills->Protected(guard));
    CHECK_FALSE(guest.native.At(guard).clipDeath);
    CHECK(guest.native.At(second).random == 4);
    CHECK(guest.native.swings.size() == 1);
    CHECK_FALSE(Dead(guard));
}

TEST_CASE_METHOD(PairGames, "Two guests compete for one NPC, the other keeps a single ordinary swing",
                 "[combat][kill-move][pair-hold][req:features/kill-moves:R1]")
{
    REQUIRE(guest.Pick(Swing()));
    REQUIRE(observer.Pick(Swing(third)));
    Frame(6);
    CHECK(guest.native.swings.size() == 1);
    CHECK(observer.native.swings.size() == 1);
    for (auto* game : {&home, &guest, &observer})
    {
        REQUIRE(game->native.calls.size() == 1);
        CHECK(game->native.calls.front().actors.attacker.body == second);
        CHECK(game->Input()->Protected(guard));
    }
    guest.Input()->Ended(guest.Active());
    Frame(6);
    CHECK_FALSE(home.Input()->Protected(guard));
    const auto next = Begin(observer, Swing(third, guard, 2));
    CHECK(next.instance.actors.attacker.body == third);
}

TEST_CASE_METHOD(PairGames, "A player cannot be claimed by two kill moves",
                 "[combat][kill-move][pair-hold][req:party/between-players:R2]")
{
    REQUIRE(guest.Pick(Swing(second, first)));
    REQUIRE(observer.Pick(Swing(third, first)));
    Frame(7);
    for (auto* game : {&home, &guest, &observer})
    {
        REQUIRE(game->native.calls.size() == 1);
        CHECK(game->native.calls.front().actors.attacker.body == second);
        CHECK(game->native.calls.front().actors.victim.body == first);
        CHECK(game->Input()->Protected(first));
    }
    guest.Input()->Ended(guest.Active());
    Frame(6);
    CHECK_FALSE(home.Input()->Protected(first));
}

TEST_CASE_METHOD(PairGames, "A swing passes through fellow riders and they become targets once off the horse",
                 "[combat][mounts][passengers][friendly-fire][kill-move][req:party/between-players:R2]")
{
    // Only the driver can draw a weapon. Put the attacker in that seat.
    REQUIRE(guest.game.Rides().Press(bay));
    Frame(7);
    REQUIRE(std::get<Driven>(host.Rides().Current(bay.actor)->state).driver.body == second);
    for (auto* passenger : {&home, &observer})
    {
        REQUIRE(passenger->game.Rides().Press(bay));
        Frame(8);
    }
    const auto& links = guest.mounts.links;
    const auto mount = [&](ActorLife aRider) {
        const auto it = links.find(aRider.actor);
        return it == links.end() ? 0u : static_cast<uint32_t>(it->second.horse.actor);
    };
    REQUIRE(mount(second) != 0);
    REQUIRE(mount(first) == mount(second));
    REQUIRE(mount(third) == mount(second));
    const auto swing = [&] {
        // The native sweep keeps the nearest remaining hit. A later actor in the cone still counts.
        for (const auto target : {first, third, guard})
        {
            const auto side = target == guard ? CombatSide::NpcCopy : CombatSide::OtherPlayer;
            if (!CombatCallbacks::RideTogether(CombatSide::Here, side, mount(second), mount(target)))
            {
                guest.combat.input->Landed({second, target, 18});
                break;
            }
        }
        Frame(7);
    };
    swing();
    REQUIRE(home.combat.hits.size() == 1);
    CHECK(home.combat.hits.front().victim == guard);
    CHECK(observer.combat.hits.empty());

    // Even an unfiltered contact which reached the host cannot hurt a fellow rider.
    guest.combat.input->Landed({second, first, 30});
    guest.combat.input->Landed({second, third, 30});
    home.combat.input->Landed({first, second, 30});
    REQUIRE(guest.Pick(Swing(second, first)));
    Frame(7);
    CHECK(home.combat.hits.size() == 1);
    CHECK(observer.combat.hits.empty());
    CHECK(guest.combat.hits.empty());
    CHECK(guest.native.calls.empty());
    const auto link = guest.mounts.Remove(second.actor);
    guest.game.Rides().Detached({link});
    Frame(8);
    REQUIRE(mount(second) == 0);
    swing();
    REQUIRE(home.combat.hits.size() == 2);
    CHECK(home.combat.hits.back().victim == first);
}

TEST_CASE_METHOD(PairGames, "The kill move cannot claim a ridden victim or its driver",
                 "[mounts][combat][kill-move][pair-hold][req:features/kill-moves:R2]")
{
    REQUIRE(host.Rides().Press(bay));
    Frame(7);
    REQUIRE(std::holds_alternative<Driven>(host.Rides().Current(bay.actor)->state));
    REQUIRE(guest.Pick(Swing(second, bay)));
    Frame(5);
    REQUIRE(guest.Pick(Swing(second, first, 2)));
    Frame(5);
    CHECK(guest.native.swings.size() == 2);
    CHECK(guest.native.calls.empty());
    CHECK(home.mounts.links.contains(first.actor));
    const auto link = home.mounts.Remove(first.actor);
    host.Rides().Detached({link});
    Frame(5);
    const auto granted = Begin(guest, Swing(second, bay, 3));
    CHECK(granted.instance.actors.victim.body == bay);
}

TEST_CASE_METHOD(PairGames, "A late grant or a failed start leaves one plain swing and releases both actors",
                 "[kill-move][pair-hold][req:features/kill-moves:R2]")
{
    const auto attack = Swing();
    REQUIRE(guest.Pick(attack));
    SECTION("A normal hit closed the window")
    {
        guest.Input()->Hit(second, attack.swing);
    }
    SECTION("A new attack replaced it")
    {
        ++guest.native.At(second).swing;
    }
    SECTION("The victim was knocked down")
    {
        guest.native.At(guard).knockedDown = true;
    }
    SECTION("The victim changed life")
    {
        guest.native.At(guard).key.body.life = LifeId{555};
    }
    SECTION("The original sweep is blocked")
    {
        guest.native.blocked = true;
    }
    SECTION("Only the lead started")
    {
        guest.native.noPartner = true;
    }
    SECTION("The native call reported failure after attachment")
    {
        guest.native.fail = true;
    }
    Frame(8);
    CHECK(guest.native.swings.size() == 1);
    CHECK(home.native.calls.empty());
    CHECK_FALSE(guest.native.At(second).instance);
    CHECK_FALSE(guest.native.At(second).killFlag);
    CHECK_FALSE(guest.native.At(guard).clipDeath);
    CHECK(guest.native.At(second).random == 4);
    CHECK_FALSE(home.Input()->Protected(guard));
    CHECK_FALSE(Dead(guard));
    REQUIRE(observer.Pick(Swing(third)));
    Frame(4);
    REQUIRE(observer.native.At(guard).instance);
}

TEST_CASE_METHOD(PairGames, "Only an approved replay sweep can bypass a blocked mark and restrict the victim",
                 "[kill-move][replay][pair-hold][req:features/kill-moves:E8]")
{
    guest.native.blocked = true;
    guest.native.stopBoth = GENERATE(true, false);
    bool succeeds = false;
    SECTION("The approved victim mark")
    {
        succeeds = true;
    }
    SECTION("A different sweep stays blocked")
    {
        guest.native.otherSweep = true;
    }
    SECTION("A clip without both kill flags never owns controls")
    {
        guest.native.missingFlag = true;
    }
    const auto original = guest.native.At(second).place;
    const auto active = Begin(home, Swing(guard, second));
    REQUIRE(guest.native.calls.size() == 1);
    CHECK(guest.native.restrictions == (succeeds ? 1 : 0));
    if (succeeds)
    {
        CHECK(guest.native.At(second).controls == 0);
        CHECK(guest.native.At(second).camera == 7);
        CHECK(guest.native.At(second).place == home.native.At(second).place);
    }
    else
    {
        CHECK(guest.native.At(second).place == original);
        CHECK(guest.native.At(second).controls == 31);
        CHECK_FALSE(guest.native.At(second).instance);
    }
    home.Input()->Ended(active);
    Frame(8);
    CHECK(guest.native.At(second).controls == 31);
    CHECK(guest.native.At(second).camera == 2);
    CHECK_FALSE(guest.native.At(second).killFlag);
    if (succeeds)
        CHECK(guest.native.stopped.size() == (guest.native.stopBoth ? 1 : 2));
}

TEST_CASE_METHOD(PairGames, "A later unrelated instance survives cleanup when the starter disconnects",
                 "[kill-move][pair-hold][session-exit][req:features/kill-moves:E4]")
{
    const auto active = Begin(guest, Swing(second, third));
    REQUIRE(observer.native.At(third).controls == 0);
    auto replacement = observer.Active().instance;
    replacement.id = InstanceId{902};
    observer.native.At(second).instance = replacement;
    host.Leave(ben);
    Frame(6);
    CHECK(observer.native.At(second).instance == replacement);
    CHECK_FALSE(observer.native.At(third).instance);
    CHECK(observer.native.At(third).controls == 31);
    CHECK(observer.native.At(third).camera == 2);
    CHECK_FALSE(home.Input()->Protected(third));
    CHECK_FALSE(Dead(third));
    CHECK(home.native.awards.empty());
    CHECK(active.instance.id != replacement.id);
}

TEST_CASE_METHOD(PairGames, "A paused native load cannot start a wind-up or a pending pair",
                 "[kill-move][load][req:features/session:R3]")
{
    REQUIRE(host.Save());
    Frame(4);
    REQUIRE(home.files.saves == 1);
    host.Files({home.files.key, home.files.saved});
    Frame();
    REQUIRE(home.Pick(Swing(first)));
    host.Update();
    home.files.result = LoadResult::Pending;
    REQUIRE(host.Load(WorldId{991}, home.files.saved));
    REQUIRE(home.Input()->Read());
    CHECK_FALSE(home.Input()->Read()->accepting);
    CHECK_FALSE(home.Pick(Swing(first, guard, 2)));
    Frame(4);
    CHECK(home.native.swings.size() == 1);
    CHECK(home.native.calls.empty());
}

TEST_CASE_METHOD(PairGames, "A refused native load reopens the original world's selection callback",
                 "[kill-move][load][req:features/session:R3]")
{
    REQUIRE(host.Save());
    Frame(4);
    host.Files({home.files.key, home.files.saved});
    Frame();
    const auto input = home.Input();
    home.files.result = LoadResult::Refused;
    REQUIRE(host.Load(WorldId{991}, home.files.saved));
    CHECK_FALSE(home.Pick(Swing(first)));
    Frame(4);
    REQUIRE(home.Input() == input);
    REQUIRE(home.Pick(Swing(first, guard, 2)));
    Frame(6);
    REQUIRE(home.native.calls.size() == 1);
    CHECK(home.native.swings.size() == 1);
}

TEST_CASE_METHOD(PairGames, "Another selection callback cannot reopen a swing after its ordinary hit",
                 "[combat][kill-move][pair-hold][req:features/kill-moves:R2]")
{
    const auto swing = Swing();
    const auto kills = guest.Input();
    REQUIRE(guest.Pick(swing));
    kills->Hit(swing.attacker, swing.swing);
    const SelectedSwing repeat{swing, {guest.native.At(second).key, guest.native.At(guard).key}, true};
    REQUIRE(kills->Select(repeat, PairSource::Selection));
    Frame(7);
    CHECK(guest.native.swings.size() == 1);
    CHECK(guest.native.calls.empty());
    CHECK_FALSE(kills->Protected(guard));
}

TEST_CASE_METHOD(PairGames, "A local selection on a copy cannot start another player's ordinary swing",
                 "[combat][kill-move][copies][req:general/same-on-every-game:R4]")
{
    REQUIRE(observer.Pick(Swing()));
    REQUIRE(home.Pick(Swing()));
    Frame(6);
    CHECK(home.native.swings.empty());
    CHECK(observer.native.swings.empty());
    CHECK(observer.native.calls.empty());
}

TEST_CASE_METHOD(PairGames, "The worker defers selection, the input frame swings, only the grant can start the pair",
                 "[kill-move][pair-hold][req:features/kill-moves:R2]")
{
    const auto attack = Swing();
    const auto input = guest.Input();
    const auto before = input->Read();
    REQUIRE(before);
    REQUIRE(guest.native.input == input);
    REQUIRE(guest.game.Kills().Settled());
    bool deferred{};
    std::thread worker([&] { deferred = guest.native.Pick(*input, attack); });
    worker.join();
    REQUIRE(deferred);
    CHECK(guest.native.swings == std::vector{attack});
    CHECK(guest.native.calls.empty());
    CHECK_FALSE(guest.game.Kills().Settled());
    CHECK_FALSE(input->Protected(guard));

    size_t starts{};
    SECTION("Only the serial update can submit the request")
    {
        Frame();
        CHECK(guest.native.calls.empty());
        CHECK_FALSE(guest.game.Kills().Settled());
        Frame();
        REQUIRE(guest.native.calls.size() == 1);
        starts = 1;
        const auto active = guest.Active();
        CHECK(guest.native.calls.front().instance == active.instance.id);
        CHECK(input->Protected(guard));
        CHECK(before->claims.empty());
        input->Ended(active);
    }
    SECTION("The ordinary hit already happened by the first drain")
    {
        guest.native.At(second).hit = true;
        input->Hit(second, attack.swing);
    }
    SECTION("The target registration changed after sending but before grant")
    {
        Frame();
        ++guest.native.At(guard).key.registration;
    }
    SECTION("The ordinary hit closed the admitted swing")
    {
        Frame();
        input->Hit(second, attack.swing);
    }
    Frame(8);
    CHECK(guest.native.calls.size() == starts);
    CHECK(guest.native.swings == std::vector{attack});
    CHECK_FALSE(guest.native.At(guard).instance);
    CHECK(guest.game.Kills().Settled());
    CHECK_FALSE(home.Input()->Protected(guard));
    CHECK_FALSE(Dead(guard));
}

TEST_CASE_METHOD(PairGames, "A copied selection or an unknown target cannot request a grant",
                 "[kill-move][copies][req:features/kill-moves:R2]")
{
    const auto input = guest.Input();
    CHECK_FALSE(guest.native.Pick(*input, Swing(), PairSource::Replay));
    CHECK_FALSE(guest.native.Pick(*input, Swing(), PairSource::Granted));
    REQUIRE(guest.native.Pick(*input, Swing(third)));
    CHECK(guest.native.swings.empty());
    guest.native.actors.erase(guard.actor);
    REQUIRE(guest.native.Pick(*input, Swing()));
    CHECK(guest.native.swings == std::vector{Swing()});
    CHECK(guest.game.Kills().Settled());
    Frame(6);
    CHECK(guest.native.calls.empty());
    CHECK_FALSE(home.Input()->Protected(guard));
}

TEST_CASE_METHOD(PairGames, "A swing interrupted before HitFrame settles even with an outstanding grant",
                 "[kill-move][save][req:features/kill-moves:R2]")
{
    const auto attack = Swing();
    REQUIRE(guest.native.Pick(*guest.Input(), attack));
    Frame();
    REQUIRE_FALSE(guest.game.Kills().Settled());
    SECTION("AttackStop")
    {
        guest.native.swingStates[second.actor] = {0, false, false, true};
    }
    SECTION("Recoil")
    {
        guest.native.swingStates[second.actor] = {2, true, false, true};
    }
    SECTION("Missing reply and a frozen attack")
    {
        now += 1000;
    }
    // Leave the request in transit. No HitFrame or retirement callback can help here.
    guest.game.UpdateAt(now);
    guest.game.BetweenFrames();
    CHECK(guest.game.Kills().Settled());
    Frame(7);
    CHECK(guest.native.calls.empty());
    CHECK_FALSE(home.Input()->Protected(guard));
    CHECK(host.SavingRecords());
}

TEST_CASE_METHOD(PairGames, "An NPC that breaks off a granted swing cannot hold a host save open",
                 "[kill-move][save][req:features/kill-moves:R2]")
{
    REQUIRE(home.native.Pick(*home.Input(), Swing(guard, third)));
    Frame();
    REQUIRE_FALSE(home.game.Kills().Settled());
    home.native.swingStates[guard.actor] = {};
    Frame(6);
    CHECK(home.native.calls.empty());
    CHECK(home.game.Kills().Settled());
    CHECK_FALSE(home.Input()->Protected(third));
    CHECK(host.SavingRecords());
}
