#include <Messages/SorceryMessages.h>
#include <fake/FightGames.h>
#include <limits>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(FightGames, "Only the authenticated live caster can ask the target owner to apply a spell",
                 "[Magic][Summons]")
{
    const ActorLife old{guard.actor, LifeId{3}};
    const auto post = [&](ActorLife aCaster, ActorLife aTarget, LandingKind aKind) {
        SpellLanding request{aCaster, aTarget, 123, 456};
        request.kind = aKind;
        guest.magic.input->Post(request);
    };
    post(first, first, LandingKind::Summon);
    post(second, guard, LandingKind::Summon);
    post(second, first, LandingKind::HitSpell);
    guest.magic.input->Post(
        SpellLanding{.caster = second, .target = guard, .spell = 123, .kind = LandingKind::HitSpell});
    post(second, old, LandingKind::Ordinary);
    post(second, guard, LandingKind::Raise);
    post(second, second, LandingKind::Ordinary);
    post(guard, first, LandingKind::Ordinary);
    guest.magic.input->Post(SpellLanding{second, guard, 123, 456, 0, std::numeric_limits<float>::infinity()});
    Frames(7);
    CHECK(home.magic.attempts.empty());
    CHECK(guest.magic.attempts.empty());
    CHECK(host.SpellCounts().rejected == 9);
    CHECK(host.SpellCounts().refused == 0);
    host.SetPlayer(ben, {second, false});
    post(second, second, LandingKind::Summon);
    Frames(7);
    CHECK(home.magic.attempts.empty());
}
TEST_CASE_METHOD(FightGames, "No borrowed channels, fake commanders, forged object projectiles or old-world flashes",
                 "[Magic]")
{
    JoinThird();
    guest.magic.input->Post(HandCast{guard, 0x12fcd, 1, false, true});
    guest.magic.input->Post(HandCast{second, 0x12fcd, 4, false, true});
    guest.magic.input->Post(SpellFlight{.object = 0x123, .projectile = 0x444, .cell = 0x321, .spell = 0x12fcd});
    guest.magic.input->Post(SpellFlight{.shooter = guard, .projectile = 0x444, .cell = 0x321});
    guest.magic.input->Post(SpellFlight{.projectile = 0xe4cb5, .cell = 0x321, .weapon = 0x123, .spell = 0xe4cb7});
    guest.magic.input->Post(SpellFlight{.projectile = 0xe4cb5, .cell = 0x321, .spell = 0xe4cb7});
    guest.magic.input->Post(SpellFlight{.shooter = first, .projectile = 7, .cell = 2, .spell = 9, .remote = true});
    guest.magic.input->Post(
        SpellFlight{.shooter = second, .object = 5, .projectile = 7, .cell = 2, .spell = 9, .remote = true});
    guest.magic.Set({second, first});
    Session stale(WorldId{0x10019}, ben, ana);
    stale.Send(MessageFrom<RequestEffectBurst>({second, 0x13ca9}));
    for (auto& packet : stale.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    Frames(10);
    for (const auto* side : {&home, &other})
    {
        CHECK(side->magic.casts.empty());
        CHECK(side->magic.launches.empty());
        CHECK(side->magic.bursts.empty());
        CHECK_FALSE(side->magic.known.contains(second.actor));
    }
}
