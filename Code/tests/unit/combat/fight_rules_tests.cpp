#include <catch2/catch.hpp>
#include <combat/rules/Credits.h>
#include <combat/rules/Groups.h>
#include <combat/rules/Hits.h>
#include <combat/rules/Target.h>

using namespace Coop;

namespace
{
constexpr PlayerId host{1}, guest{2};
constexpr ActorLife hostBody{SubjectId{0x14}, LifeId{1}}, guestBody{SubjectId{0x20}, LifeId{1}};
constexpr ActorLife bandit{SubjectId{0x30}, LifeId{4}};

CopyView View(PlayerId aHere = host)
{
    CopyView view;
    view.here = aHere;
    view.host = host;
    view.local = aHere == host ? hostBody : guestBody;
    const auto add = [&](ActorLife aBody, PlayerId aOwner, bool aPlayer) {
        auto& row = view.actors[aBody.actor];
        row.record.owner = aOwner;
        row.record.player = aPlayer;
        row.record.actor.body = aBody;
        row.binding = ActorKey{.body = aBody, .registration = 1};
        row.ready = true;
    };
    add(hostBody, host, true);
    add(guestBody, guest, true);
    add(bandit, host, false);
    return view;
}
} // namespace

TEST_CASE("A credited kill waits for the victim's recorded death and pays once", "[combat][credit]")
{
    auto view = View();
    const KillCredit kill{guestBody, bandit};
    CHECK(AcceptKill(view, kill));
    CHECK_FALSE(AcceptKill(View(guest), kill));
    CHECK_FALSE(AcceptKill(view, {bandit, guestBody}));

    CHECK(ConfirmKill(view, {}, kill, 1000, 999) == CreditStep::Wait);
    CHECK(ConfirmKill(view, {}, kill, 1000, 1000) == CreditStep::Expire);
    view.actors[bandit.actor].record.actor.state.dead = true;
    CHECK(ConfirmKill(view, {}, kill, 1000, 1000) == CreditStep::Publish);
    CHECK(ConfirmKill(view, {{bandit.actor, bandit.life}}, kill, 1000, 0) == CreditStep::Drop);
    view.actors[bandit.actor].record.actor.body.life = LifeId{5};
    CHECK(ConfirmKill(view, {}, kill, 1000, 0) == CreditStep::Drop);
}

TEST_CASE("A fall names another killer but awards this game's own player afterwards", "[combat][credit]")
{
    auto view = View(guest);
    CHECK(PlanFall(view, {guestBody, bandit}, 0, false, 100).step == FallStep::Wait);
    view.actors[bandit.actor].record.actor.state.dead = true;
    const auto own = PlanFall(view, {guestBody, bandit}, 0, false, 100);
    CHECK(own.step == FallStep::Fall);
    CHECK(own.award);
    CHECK_FALSE(own.killer);
    CHECK(own.until == 5100);
    CHECK(PlanFall(view, {guestBody, bandit}, own.until, true, 5099).step == FallStep::Award);
    CHECK(PlanFall(view, {guestBody, bandit}, own.until, true, 5100).step == FallStep::Expire);
    const auto other = PlanFall(view, {hostBody, bandit}, 0, false, 100);
    CHECK(other.killer == hostBody);
    CHECK_FALSE(other.award);
    CHECK(PlanFall(View(), {guestBody, bandit}, 0, false, 100).step == FallStep::Drop);
}

TEST_CASE("The host reports player kills of its NPCs and suppresses player killers of players", "[combat][credit]")
{
    CHECK(JudgeKill(CombatSide::OtherPlayer, CombatSide::Npc, false) == KillNotice::Report);
    CHECK(JudgeKill(CombatSide::Npc, CombatSide::Here, false) == KillNotice::Native);
    CHECK(JudgeKill(CombatSide::Here, CombatSide::OtherPlayer, false) == KillNotice::Suppress);
    CHECK(JudgeKill(CombatSide::Here, CombatSide::Here, true) == KillNotice::Native);
}

TEST_CASE("A published fight leaves out the dead, the party and earlier lives", "[combat][fight]")
{
    const ActorFacts player{guestBody, guest, true, true};
    const ActorFacts foe{bandit, host, false, true};
    const Fight seen{guestBody, 1, 7, hostBody, {hostBody, bandit}};
    const std::vector<ActorFacts> facts{{hostBody, host, true, true}, foe};
    const auto fight = ResolveFight(guest, seen, player, facts);
    REQUIRE(fight);
    CHECK(fight->enemies == std::vector{bandit});
    CHECK(fight->target == ActorLife{});
    auto dead = facts;
    dead[1].alive = false;
    CHECK(ResolveFight(guest, seen, player, dead)->enemies.empty());
    dead = facts;
    dead[1].body.life = LifeId{5};
    CHECK(ResolveFight(guest, seen, player, dead)->enemies.empty());
    CHECK_FALSE(ResolveFight(host, seen, player, facts));
    CHECK_FALSE(ResolveFight(guest, seen, player, std::span{facts}.first(1)));
}

TEST_CASE("An actor that never fought stays silent until its fight changes", "[combat][fight]")
{
    const Fight idle{bandit};
    const Fight busy{bandit, 1};
    CHECK_FALSE(ReportsFight(nullptr, idle));
    CHECK(ReportsFight(nullptr, busy));
    CHECK_FALSE(ReportsFight(&busy, busy));
    CHECK(ReportsFight(&busy, idle));
}

TEST_CASE("Copies skip native fights but may keep their detection pass", "[combat][copy]")
{
    CHECK(DecideCombatUpdate(ActorMode::Local, true) == CombatStep::Native);
    CHECK(DecideCombatUpdate(ActorMode::Copy, true) == CombatStep::Search);
    CHECK(DecideCombatUpdate(ActorMode::Hidden, false) == CombatStep::Skip);
    CHECK(BlockCombat(ActorMode::Copy, false));
    CHECK_FALSE(BlockCombat(ActorMode::Copy, true));
    CHECK(HoldGroup(2, 2));
    CHECK_FALSE(HoldGroup(2, 1));
    CHECK_FALSE(HoldGroup(0, 0));
}

TEST_CASE("A mirrored list of foes does not start a reciprocal fight", "[combat][target]")
{
    const auto mirrored = JudgeAttack(CombatSide::OtherPlayer, 0xFF, false, false);
    CHECK_FALSE(mirrored.allowed);
    CHECK(mirrored.flags == 0);
    CHECK(JudgeAttack(CombatSide::Npc, 0xFF, false, false).flags == 0xFF);
    CHECK(JudgeAttack(CombatSide::OtherPlayer, 0xFF, false, true).allowed);
}

TEST_CASE("One changed member refreshes its group, its enemies and a flagged player", "[combat][copy]")
{
    ActorRecord record;
    record.owner = host;
    record.actor.body = bandit;
    const Fight fight{bandit, 1, 3, guestBody, {guestBody}};
    CHECK_FALSE(RefreshFight(record, &fight, {}, {{host, 3}}));
    CHECK(RefreshFight(record, &fight, {SubjectId{0x99}}, {{host, 3}}));
    CHECK_FALSE(RefreshFight(record, &fight, {SubjectId{0x99}}, {{guest, 3}}));
    CHECK(RefreshFight(record, &fight, {guestBody.actor}, {}));
    record.player = true;
    const Fight flagged{bandit, 1};
    CHECK(RefreshFight(record, &flagged, {SubjectId{0x99}}, {}));
}

TEST_CASE("A fight display retries for one second", "[combat][copy]")
{
    CHECK_FALSE(PlanDisplay(0, false, 50).present);
    const auto first = PlanDisplay(0, true, 50);
    CHECK(first.present);
    CHECK(PlanDisplay(first.until, false, 1049).present);
    const auto last = PlanDisplay(first.until, false, 1050);
    CHECK(last.expired);
    CHECK_FALSE(last.present);
}

TEST_CASE("Damage relays only a player's live strike and effects stay with the owner", "[combat][hit]")
{
    DamageFacts hit{.route = HitRoute::Relay, .mode = ActorMode::Copy, .playing = true};
    CHECK(JudgeDamage(hit) == DamageStep::Relay);
    hit.killMove = true;
    CHECK(JudgeDamage(hit) == DamageStep::Block);
    hit = {.route = HitRoute::Relay, .mode = ActorMode::Copy, .playing = true, .effect = true};
    CHECK(JudgeDamage(hit) == DamageStep::Block);
    hit = {.route = HitRoute::Native, .mode = ActorMode::Local};
    CHECK(JudgeDamage(hit) == DamageStep::Native);
    hit.protect = true;
    CHECK(JudgeDamage(hit) == DamageStep::Block);
}

TEST_CASE("A refused strike still uses up its sequence", "[combat][hit]")
{
    const Strike strike{guestBody, bandit, 10, 0, 5};
    const ActorFacts attacker{guestBody, guest, true, true};
    ActorFacts victim{bandit, host, false, true};
    auto receipt = ReceiveStrike(guest, strike, 4, attacker, victim, {}, {});
    CHECK((receipt.spend && receipt.deliver));
    victim.alive = false;
    receipt = ReceiveStrike(guest, strike, 4, attacker, victim, {}, {});
    CHECK((receipt.spend && !receipt.deliver));
    CHECK_FALSE(ReceiveStrike(guest, strike, 5, attacker, victim, {}, {}).spend);
    CHECK_FALSE(ReceiveStrike(host, strike, 4, attacker, victim, {}, {}).spend);
}

TEST_CASE("A delivered strike waits its turn and provokes only a harmed NPC", "[combat][hit]")
{
    const auto view = View();
    const Strike strike{guestBody, bandit, 10, 0, 5};
    const auto held = PlanDelivery(view, strike, 0, true, 100);
    CHECK(held.step == DeliveryStep::Wait);
    const auto ready = PlanDelivery(view, strike, held.until, false, 1099);
    CHECK(ready.step == DeliveryStep::Apply);
    CHECK(ready.provoke);
    CHECK(PlanDelivery(view, strike, held.until, false, 1100).step == DeliveryStep::Expire);
    CHECK(PlanDelivery(View(guest), strike, 0, false, 100).step == DeliveryStep::Drop);
    CHECK_FALSE(PlanDelivery(view, {guestBody, bandit, 0, 5, 6}, 0, false, 100).provoke);
}

TEST_CASE("The attacker's meter shows at once and again when the health falls", "[combat][hit]")
{
    auto view = View(guest);
    view.actors[bandit.actor].record.actor.state.health.current = 80;
    const auto relay = RelayStrike(view, {guestBody, bandit, 10, 0, 5}, true, 100);
    REQUIRE(relay.send);
    REQUIRE(relay.meter);
    auto meter = *relay.meter;
    CHECK(StepMeter(view, meter, 100) == MeterStep::Show);
    meter.shown = true;
    CHECK(StepMeter(view, meter, 200) == MeterStep::Wait);
    view.actors[bandit.actor].record.actor.state.health.current = 70;
    CHECK(StepMeter(view, meter, 200) == MeterStep::ShowLast);
    CHECK(StepMeter(view, meter, 1600) == MeterStep::Drop);
    CHECK_FALSE(RelayStrike(view, {guestBody, bandit, 10, 0, 5}, false, 100).send);
    CHECK_FALSE(RelayStrike(view, {guestBody, hostBody, 10, 0, 5}, true, 100).meter);
}

TEST_CASE("Friends and allies tolerate hits by their own settings", "[combat][hit]")
{
    CHECK(JudgeTolerance({.relation = 1}).source == ToleranceSource::None);
    CHECK(JudgeTolerance({.relation = 2}).source == ToleranceSource::Ally);
    CHECK(JudgeTolerance({.relation = 3, .fighting = true}).source == ToleranceSource::FriendFighting);
    CHECK(JudgeTolerance({.relation = 1, .commanded = true}).source == ToleranceSource::Ally);
    const auto forgiving = JudgeTolerance({.relation = 3, .forgiving = true});
    CHECK(forgiving.source == ToleranceSource::Fixed);
    CHECK(forgiving.hits == 1000);
}

TEST_CASE("Anger ends when its NPC finds a player or loses the one who caused it", "[combat][target]")
{
    auto view = View();
    const Strike strike{guestBody, bandit, 10, 0, 5};
    const auto angry = AngerEnemy(nullptr, strike, 100);
    CHECK(angry.hostile);
    CHECK(RefreshEnemy(view, angry, nullptr, 200).hostile);
    CHECK_FALSE(RefreshEnemy(view, angry, nullptr, 30100).hostile);
    view.actors[guestBody.actor].record.actor.state.dead = true;
    const auto calm = RefreshEnemy(view, angry, nullptr, 200);
    CHECK_FALSE(calm.hostile);
    CHECK(ForgetEnemy(calm));
}

TEST_CASE("The target picker leaves Skyrim's choice of an NPC and busy fighters alone", "[combat][target]")
{
    const Enemy enemy{bandit, {}, true};
    Retarget facts{bandit, CombatSide::Npc, CombatSide::Here};
    CHECK(MayRetarget(facts, &enemy));
    CHECK_FALSE(MayRetarget(facts, nullptr));
    facts.chosen = CombatSide::Npc;
    CHECK_FALSE(MayRetarget(facts, &enemy));
    facts.chosen = CombatSide::OtherPlayer;
    facts.attacking = true;
    CHECK_FALSE(MayRetarget(facts, &enemy));
    CHECK(NeedsSight({.known = true, .lost = true, .detection = 5}));
    CHECK_FALSE(NeedsSight({.known = true, .detection = 5}));
    CHECK_FALSE(NeedsSight({.lost = true, .sneaking = true}));
}
