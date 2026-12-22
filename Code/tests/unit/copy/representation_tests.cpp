#include <EngineNames.h>
#include <catch2/catch.hpp>
#include <cmath>
#include <copy/rules/Attributes.h>
#include <copy/rules/Population.h>
#include <copy/rules/Representation.h>
#include <limits>
#include <tuple>
using namespace Coop;

TEST_CASE("Only a race change with an attached model needs a new skeleton", "[copies][copy-looks]")
{
    CHECK(DecideAppearance(false, true) == AppearanceUpdate::Parts);
    CHECK(DecideAppearance(false, false) == AppearanceUpdate::Parts);
    CHECK(DecideAppearance(true, false) == AppearanceUpdate::SwitchRace);
    CHECK(DecideAppearance(true, true) == AppearanceUpdate::SwitchRaceAndRebuild);
    CHECK(AppearanceEquipFlags(AppearanceUpdate::Parts) == 0);
    CHECK(AppearanceEquipFlags(AppearanceUpdate::SwitchRace) == 0);
    // Bit 0x20 reloads 3D (detaching Havok on NPC copies), bit 0x04 rebuilds the head, bit 0x10 reattaches Havok.
    CHECK(AppearanceEquipFlags(AppearanceUpdate::SwitchRaceAndRebuild) == 0x34);
}

TEST_CASE("The same life can fall once and can never stand up again", "[copies][death]")
{
    const PlayerId owner{2};
    const ActorLife body{PlayerSubject(owner), LifeId{4}};
    const ActorLife next{body.actor, LifeId{5}};
    ActorRole role{body, owner, true, true};

    CHECK(DecideLife(&role, owner, body, true, false) == LifeStep::Retain);
    CHECK(DecideLife(&role, owner, body, false, false) == LifeStep::Die);
    role.alive = false;
    CHECK(DecideLife(&role, owner, body, false, false) == LifeStep::Retain);
    CHECK(DecideLife(&role, owner, body, true, false) == LifeStep::Reject);
    CHECK(DecideLife(&role, owner, next, true, false) == LifeStep::Replace);
    CHECK(DecideLife(&role, owner, next, true, true) == LifeStep::Reject);
    CHECK(DecideLife(&role, PlayerId{3}, next, true, false) == LifeStep::Reject);
}

TEST_CASE("A horse runs both native actor jobs only on the driving game", "[copies][mounts]")
{
    for (const auto job : {ActorJob::Update, ActorJob::ChoosePackage})
    {
        CHECK(DecideActorStep(job, ActorMode::Local, false, false) == ActorStep::Native);
        CHECK(DecideActorStep(job, ActorMode::Hidden, false, false) == ActorStep::Suppress);
        for (const auto mode : {ActorMode::Copy, ActorMode::Local})
        {
            CHECK(DecideActorStep(job, mode, false, true) == ActorStep::Suppress);
            CHECK(DecideActorStep(job, mode, true, false) == ActorStep::Native);
            CHECK(DecideActorStep(job, mode, true, true) == ActorStep::Native);
        }
    }
    CHECK(DecideActorStep(ActorJob::Update, ActorMode::Copy, false, false) == ActorStep::MaintainCopy);
    CHECK(DecideActorStep(ActorJob::ChoosePackage, ActorMode::Copy, false, false) == ActorStep::KeepIdle);
}

TEST_CASE("Nothing replaces a copy's idle package; an empty slot and other actors take any", "[copies][scenes]")
{
    CHECK_FALSE(TakesPackage(ActorStep::KeepIdle, false, false));
    CHECK(TakesPackage(ActorStep::KeepIdle, false, true));
    CHECK(TakesPackage(ActorStep::KeepIdle, true, false));
    for (const auto step : {ActorStep::Native, ActorStep::Suppress, ActorStep::MaintainCopy})
        for (const bool idle : {false, true})
            CHECK(TakesPackage(step, false, idle));
}

TEST_CASE("A copy finishes a native death once after it falls free of the pair", "[copies][kill-move]")
{
    CHECK(MaintainCopyLife({}) == CopyLifeAction::DeferKill);
    CHECK(MaintainCopyLife({.clipDeath = true}) == CopyLifeAction::None);
    CopyVitality body{.dead = true, .dying = true};
    CHECK(MaintainCopyLife(body) == CopyLifeAction::None);
    body.lying = body.paired = true;
    CHECK(MaintainCopyLife(body) == CopyLifeAction::None);
    body.paired = false;
    CHECK(MaintainCopyLife(body) == CopyLifeAction::FinishDeath);
    body.dying = false;
    CHECK(MaintainCopyLife(body) == CopyLifeAction::None);
}

TEST_CASE("The registration, model and graph have separate lifetimes", "[copies][lifetime]")
{
    constexpr ActorLife life{SubjectId{2}, LifeId{3}};
    const ActorKey key{WorldId{1}, life, 33, 4, 5, 6};
    const ActorReport target{life};
    const Representation row{{PlayerId{7}, true, target}, key, true};
    CHECK(AllowActivity(nullptr, key, false, Activity::Script));
    CHECK(CurrentCallback(&row, key));
    NativeActor seen{key, true};
    ++seen.key.graph;
    CHECK_FALSE(CurrentCallback(&row, seen.key));
    CHECK(DecideBuild(key.world, life, &target, key, seen) == BuildStep::Ready);
    seen.weaponChanging = true;
    CHECK(DecideBuild(key.world, life, &target, key, seen) == BuildStep::State);
    seen.key.model = 0;
    CHECK(DecideBuild(key.world, life, &target, key, seen) == BuildStep::Wait);
    ++seen.key.registration;
    CHECK(DecideBuild(key.world, life, nullptr, key, seen) == BuildStep::Stale);
    CHECK(DecideBuild(WorldId{2}, life, &target, {}, seen) == BuildStep::Stale);
}

TEST_CASE("An NPC copy whose face its game generated still takes its owner's package", "[copies][lifetime]")
{
    // A fox's copy read its own face values; the host reported the unset ones. Choosing can only change the base or
    // name of an NPC, so a face difference must not hold the copy before its state.
    constexpr ActorLife life{SubjectId{2}, LifeId{3}};
    const ActorKey key{WorldId{1}, life, 33, 4, 5, 6};
    ActorReport target{life};
    target.looks.base = 0x829b3;
    target.looks.name = "Fox";
    target.looks.face.sliders.fill(std::numeric_limits<float>::max());
    target.state.package = 0x10d485;
    NativeActor seen{key, true};
    seen.npcBase = 0x829b3;
    seen.looks = target.looks;
    seen.looks.face.sliders.fill(0.5F);
    CHECK(DecideBuild(key.world, life, &target, key, seen) == BuildStep::State);
    seen.state.package = target.state.package;
    CHECK(DecideBuild(key.world, life, &target, key, seen) == BuildStep::Ready);

    seen.looks.name = "Wolf"; // A name is still chosen.
    CHECK(DecideBuild(key.world, life, &target, key, seen) == BuildStep::Appearance);
    CHECK(ChooseNpc(seen, target.looks).name == "Fox");
    seen.looks.name = "Fox";
    seen.npcBase = 0xff000801; // So is another template's base for a leveled one.
    seen.looks.base = 0x23ab7;
    CHECK(DecideBuild(key.world, life, &target, key, seen) == BuildStep::Appearance);
    CHECK(ChooseNpc(seen, target.looks).pick == 0x829b3);

    seen = {key, true}; // A player's copy takes the whole face.
    seen.looks = target.looks;
    seen.looks.face.sliders.fill(0.5F);
    CHECK(DecideBuild(key.world, life, &target, key, seen) == BuildStep::Appearance);
}

TEST_CASE("A registered copy never runs local AI or damage while its serial view catches up", "[copies]")
{
    for (const auto activity : {Activity::Ai, Activity::Damage, Activity::Script, Activity::Award})
    {
        CHECK(AllowEngineActivity(false, activity));
        CHECK_FALSE(AllowEngineActivity(true, activity));
        CHECK_FALSE(AllowEngineActivity(true, activity, true));
    }
    CHECK_FALSE(AllowEngineActivity(true, Activity::Render));
    CHECK(AllowEngineActivity(true, Activity::Render, true));
}

TEST_CASE("Unfinished native writes are checked without reissuing the command", "[copies][hands]")
{
    const ActorKey key{WorldId{1}, {SubjectId{2}, LifeId{3}}, 33, 4, 5, 6};
    for (const auto step : {BuildStep::Inventory, BuildStep::Hands})
        CHECK(AfterBuild(step, step, key, key) == BuildWork::Observe);
    CHECK(AfterBuild(BuildStep::State, BuildStep::State, key, key) == BuildWork::Sleep);
    CHECK(AfterBuild(BuildStep::Hands, BuildStep::State, key, key) == BuildWork::Apply);
    CHECK(AfterBuild(BuildStep::Paint, BuildStep::Paint, key, key) == BuildWork::Sleep);
    CHECK(AfterBuild(BuildStep::Hands, BuildStep::Ready, key, key) == BuildWork::Sleep);
}

TEST_CASE("Only unregistered spawns get a bounded retry after native creation fails", "[copies][summon]")
{
    ActorRecord npc;
    npc.actor.body = {NpcSubject(0xff000122), LifeId{1}};
    const auto retry = [&](const BuildRetry* previous, uint64_t now) {
        return RetryBuild(BuildStep::Create, BuildStep::Create, npc, {}, previous, now);
    };
    const auto first = retry(nullptr, 1000);
    REQUIRE(first);
    CHECK(first->due == 1250);
    const auto second = retry(&*first, 1250);
    REQUIRE(second);
    CHECK(second->due == 2250);
    const auto third = retry(&*second, 2250);
    REQUIRE(third);
    CHECK(third->due == 4250);
    CHECK_FALSE(retry(&*third, 4250));
    CHECK_FALSE(RetryBuild(BuildStep::Create, BuildStep::Ready, npc, {}, &*first, 1251));
    npc.actor.body.actor = NpcSubject(0x1122);
    CHECK_FALSE(retry(nullptr, 1000));
    npc.player = true;
    CHECK(retry(nullptr, 1000));
}

TEST_CASE("Only well formed face data reaches a player's copies", "[copies][copy-looks]")
{
    const PlayerId host{1};
    const ActorRole role{{SubjectId{3}, LifeId{4}}, PlayerId{2}, true};
    ActorReport report{role.body, {7, 0x13746, "Ria", true, 50}};
    report.looks.tints.push_back({"textures/face.dds", 0.75f, 0, 1});
    const auto accepts = [&] { return DecideActorReport(host, role.owner, &role, report, false).has_value(); };
    CHECK(accepts());
    report.looks.tints.front().Alpha = 1.5f;
    CHECK_FALSE(accepts());
    report.looks.tints.front().Alpha = 1.f;
    report.looks.tints.front().Name = "../other.dds";
    CHECK_FALSE(accepts());
    report.looks.tints.clear();
    report.looks.face.sliders[0] = std::numeric_limits<float>::infinity();
    CHECK_FALSE(accepts());
}

TEST_CASE("A missing face material never blocks equipment and paint resumes when it arrives", "[copies][copy-looks]")
{
    const ActorKey key{WorldId{1}, {SubjectId{2}, LifeId{3}}, 33, 4, 5, 6};
    ActorReport target{key.body};
    target.looks.tints.push_back({"skin.dds", 1.f, 12, 1});
    target.inventory = {{ItemId{0x05000800}, 1, true}};
    NativeActor seen{key, true};
    CHECK(DecideBuild(key.world, key.body, &target, key, seen) == BuildStep::Paint);
    seen.faceMaterial = false;
    CHECK(DecideBuild(key.world, key.body, &target, key, seen) == BuildStep::Inventory);
    seen.inventory = target.inventory;
    CHECK(DecideBuild(key.world, key.body, &target, key, seen) == BuildStep::Ready);
    seen.faceMaterial = true;
    CHECK(DecideBuild(key.world, key.body, &target, key, seen) == BuildStep::Paint);
}

TEST_CASE("Only unannounced NPCs on a guest lose AI and 3D", "[copies][guest-own-npc]")
{
    CHECK(DecideActorMode(false, false, false) == ActorMode::Local);
    CHECK(DecideActorMode(true, true, false) == ActorMode::Local);
    CHECK(DecideActorMode(true, false, false) == ActorMode::Hidden);
    CHECK(DecideActorMode(true, false, true) == ActorMode::Copy);
    CHECK(DecideActorMode(false, false, true) == ActorMode::Copy);
}

TEST_CASE("The host never emits the player or a duplicate from the process list", "[copies][discovery]")
{
    CopyView view;
    view.retired.emplace(SubjectId{40}, LifeId{1});
    const std::vector<NpcObservation> seen{{0x14, 1, ActorReport{}}, {0, 5, ActorReport{}}, {40, 2, ActorReport{}},
                                           {40, 2, ActorReport{}},   {41, 3, {}},           {42, 0, ActorReport{}}};
    auto first = ComparePopulation(view, {}, seen);
    REQUIRE(first.changed.size() == 1);
    CHECK(first.changed.front().body == ActorLife{SubjectId{40}, LifeId{2}});
    const auto again = ComparePopulation(view, first.present, seen);
    CHECK(again.changed.empty());
    CHECK(again.retired.empty());
    auto recruited = seen;
    recruited[2].teammate = true;
    const auto party = ComparePopulation(view, first.present, recruited);
    CHECK(party.present.at(SubjectId{40}).teammate);
    CHECK(party.changed.empty());
    first.present.at(SubjectId{40}).report.state.dead = true;
    const auto respawn = ComparePopulation(view, first.present, seen);
    REQUIRE(respawn.retired.size() == 1);
    REQUIRE(respawn.changed.size() == 1);
    CHECK(respawn.changed.front().body.life == LifeId{3});
}

TEST_CASE("A pool's modifiers are restored before its current value, including a lost fortification",
          "[fortified-pools]")
{
    ActorCondition seen, want;
    seen.magicka = {155, 50, 170};
    want.magicka = {175, 0, 170};
    const std::vector<PoolWrite> expected{{Vital::Magicka, PoolPart::Permanent, 175},
                                          {Vital::Magicka, PoolPart::Temporary, 0},
                                          {Vital::Magicka, PoolPart::Current, 170}};
    CHECK(ReconcilePools(seen, want) == expected);
    CHECK(ReconcilePools(want, want).empty());
    CHECK(CanRender(BuildStep::State));
    CHECK_FALSE(CanRender(BuildStep::Wait));
}

TEST_CASE("Actor reports accept Skyrim instant alpha and reject bad pool values", "[actor-state]")
{
    const PlayerId host{1};
    ActorReport report{{SubjectId{3}, LifeId{4}}, {7, 0x13746, "Ria", true, 50}};
    const auto valid = [&] { return DecideActorReport(host, host, nullptr, report, false).has_value(); };
    report.state.alpha = 2.25f;
    CHECK(valid());
    report.state.alpha = 1.75f;
    CHECK_FALSE(valid());
    report.state.alpha = 3;
    report.state.health.temporary = -26;
    CHECK(valid());
    report.state.health.temporary = std::numeric_limits<float>::infinity();
    CHECK_FALSE(valid());
}

TEST_CASE("Player subjects avoid both NPC ranges", "[copies][discovery]")
{
    CHECK(PlayerSubject(PlayerId{}) == SubjectId{});
    CHECK(PlayerSubject(PlayerId{1}) > NpcSubject(0xfeffffff));
    CHECK(PlayerSubject(PlayerId{UINT32_MAX}) < NpcSubject(0xff000000));
}

TEST_CASE("An unfinished player copy can retire before the first published binding", "[copies][lifetime]")
{
    const ActorKey key{WorldId{7}, {PlayerSubject(PlayerId{2}), LifeId{1}}, 0xff000812, 1};
    const NativeActor copy{key, false};
    CHECK(DecideBuild(key.world, key.body, nullptr, {}, copy) == BuildStep::Retire);
    CHECK(RemovalBlocked(key.body, copy));
    CHECK_FALSE(RemovalBlocked(key.body, {}));
    const ActorLife replacement{key.body.actor, LifeId{2}};
    CHECK_FALSE(RemovalBlocked(replacement, copy));
    CHECK(DecideBuild(key.world, replacement, nullptr, {}, copy) == BuildStep::Stale);
}

TEST_CASE("Only actor pools allow engine rounding in the state readback", "[actor-state]")
{
    ActorCondition state;
    state.health = {200, 0, 90};
    auto read = state;
    read.health.current = std::nextafter(90.f, 0.f);
    read.health.permanent = std::nextafter(200.f, 300.f);
    read.health.temporary = .00001f;
    CHECK(SameCondition(read, state));
    CHECK(ReconcilePools(read, state).empty());
    read.drawn = true;
    CHECK_FALSE(SameCondition(read, state));
    read = state;
    read.health.current = std::numeric_limits<float>::infinity();
    CHECK_FALSE(SameCondition(read, state));
    ActorCondition dragon;
    dragon.health = {3000, 50, 40};
    auto wounded = dragon;
    const auto ulp = std::nextafter(3000.f, 4000.f) - 3000.f;
    wounded.health.current += ulp;
    wounded.health.temporary -= ulp;
    wounded.health.permanent += ulp;
    CHECK(SameCondition(wounded, dragon));
    CHECK(ReconcilePools(wounded, dragon).empty());
    wounded.health.current += .01f;
    CHECK_FALSE(SameCondition(wounded, dragon));
    CHECK(ReconcilePools(wounded, dragon) == std::vector<PoolWrite>{{Vital::Health, PoolPart::Current, 40}});
    read.health.current = 90.01f;
    CHECK_FALSE(SameCondition(read, state));
    CHECK(ReconcilePools(read, state).size() == 1);
}

TEST_CASE("Only host NPC reports can change a horse's portable owner", "[copies][mounts]")
{
    const PlayerId host{1};
    ActorReport report{{SubjectId{3}, LifeId{4}}, {7, 0x13746, "Bay"}};
    const auto before = report.state;
    report.state.mountOwner = 0xdb1;
    REQUIRE(DecideActorReport(host, host, nullptr, report, false));
    CHECK_FALSE(SameCondition(before, report.state));
    CHECK(SameCondition(report.state, before));
    const ActorRole player{report.body, PlayerId{2}, true};
    CHECK_FALSE(DecideActorReport(host, player.owner, &player, report, false));
    const auto sold = report.state;
    report.state.mountOwner = 0;
    CHECK_FALSE(SameCondition(sold, report.state));
    CHECK(DecideActorReport(host, host, nullptr, report, false));
    report.state.mountOwner = 0xff001234;
    CHECK_FALSE(DecideActorReport(host, host, nullptr, report, false));
}

TEST_CASE("Only the initial installation of a living NPC can stand up a placed corpse",
          "[copies][death][req:general/once:R3]")
{
    const ActorKey key{WorldId{1}, {SubjectId{2}, LifeId{3}}, 33, 4, 5, 6};
    ActorReport target{key.body};
    NativeActor seen{key, true};
    seen.state.dead = true;
    const auto next = [&](bool starting) { return DecideBuild(key.world, key.body, &target, key, seen, starting); };
    CHECK(next(true) == BuildStep::Revive);
    CHECK(next(false) == BuildStep::State);
    seen.awaitingDeath = true;
    CHECK(next(true) == BuildStep::Wait);
    seen.awaitingDeath = false;
    target.state.dead = true;
    CHECK(next(true) == BuildStep::Ready);
    target.state.dead = seen.state.dead = false;
    target.state.raised = true;
    CHECK(next(true) == BuildStep::Revive);
    seen.state.raised = true;
    CHECK(next(true) == BuildStep::Ready);
}

TEST_CASE("A discrete value patch belongs to the exact actor and cannot write private or dedicated values",
          "[values][req:general/same-on-every-game:R4]")
{
    const ActorRole player{{SubjectId{9}, LifeId{1}}, PlayerId{2}, true};
    AttributeChanges update{player.body, {{32, {300, 10, 95, -5}}}};
    CHECK(AcceptValues(player.owner, &player, update));
    CHECK_FALSE(AcceptValues(PlayerId{3}, &player, update));
    for (const auto id : {17, 24, 25, 26, 31, 54, 133, 164, 255})
    {
        auto forged = update;
        forged.values[static_cast<uint8_t>(id)] = {24, 25};
        CHECK_FALSE(AcceptValues(player.owner, &player, forged));
    }
    update.body.life = LifeId{4};
    CHECK_FALSE(AcceptValues(player.owner, &player, update));
    update.body = player.body;
    update.values[32].damage = std::numeric_limits<float>::infinity();
    CHECK_FALSE(AcceptValues(player.owner, &player, update));
    const float max = std::numeric_limits<float>::max();
    update.values[32] = {max, max};
    CHECK_FALSE(AcceptValues(player.owner, &player, update));
    update.values[32] = {300, 0, std::numeric_limits<float>::quiet_NaN()};
    CHECK_FALSE(AcceptValues(player.owner, &player, update));
    CHECK(SharedValues(false).test(17));
    for (const auto pool : {Vital::Health, Vital::Magicka, Vital::Stamina})
    {
        CHECK_FALSE(SharedValues(true).test(static_cast<unsigned>(pool)));
        CHECK_FALSE(SharedValues(false).test(static_cast<unsigned>(pool)));
    }
    update.values[32] = {std::numeric_limits<float>::quiet_NaN()};
    CHECK_FALSE(AcceptValues(player.owner, &player, update));
}

TEST_CASE("Only completed equipment steps invalidate installed values", "[values][req:general/same-on-every-game:R4]")
{
    CHECK(EquipmentInstalled(BuildStep::Inventory, BuildStep::Hands));
    CHECK(EquipmentInstalled(BuildStep::Hands, BuildStep::Ready));
    CHECK_FALSE(EquipmentInstalled(BuildStep::Inventory, BuildStep::Inventory));
    CHECK_FALSE(EquipmentInstalled(BuildStep::Hands, BuildStep::Stale));
    CHECK_FALSE(EquipmentInstalled(BuildStep::State, BuildStep::Ready));
}

TEST_CASE("A copy changes only different effective faction ranks", "[copies][factions]")
{
    const std::vector<FactionRank> before{{10, 1}, {20, 0}, {30, 3}};
    const std::vector<FactionRank> after{{10, 1}, {15, 4}, {30, 0}};
    CHECK(ReconcileFactions(before, after) == std::vector<FactionRank>{{15, 4}, {20, -1}, {30, 0}});
    CHECK(ReconcileFactions(after, after).empty());
}

TEST_CASE("Actor reports cannot forge a death state or ambiguous ranks", "[copies][factions]")
{
    const PlayerId host{1};
    const ActorRole role{{SubjectId{3}, LifeId{4}}, PlayerId{2}, true};
    ActorReport report{role.body, {7, 0x13746, "Ria", true, 50}};
    auto& state = report.state;
    const auto accepts = [&] { return DecideActorReport(host, role.owner, &role, report, false).has_value(); };
    state.down = 7;
    CHECK(accepts());
    state.down = 2;
    CHECK_FALSE(accepts());
    ActorFactions membership{role.body, {{12, 0}, {15, 2}}};
    CHECK(AcceptFactions(role.owner, &role, membership));
    CHECK_FALSE(AcceptFactions(host, &role, membership));
    CHECK_FALSE(AcceptFactions(role.owner, nullptr, membership));
    auto old = membership;
    old.body.life = LifeId{8};
    CHECK_FALSE(AcceptFactions(role.owner, &role, old));
    CHECK(AcceptFactions(role.owner, &role, {role.body, {}}));
    for (const auto invalid : {FactionRank{12, 3}, FactionRank{10, 2}, FactionRank{15, -1},
                               FactionRank{0xff001122, 1}})
    {
        membership.ranks.back() = invalid;
        CHECK_FALSE(AcceptFactions(role.owner, &role, membership));
    }
}

TEST_CASE("Only unsettled hands need a delayed correction", "[copies][weapon-draw]")
{
    NativeActor copy{};
    ActorCondition target;
    const uint64_t due = 350;
    CHECK_FALSE(CorrectDraw(copy, target, nullptr, 100));
    target.drawn = true;
    CHECK(CorrectDraw(copy, target, nullptr, 100) == true);
    copy.weaponChanging = true;
    CHECK_FALSE(CorrectDraw(copy, target, nullptr, 100));
    CHECK_FALSE(CorrectDraw(copy, target, &due, 349));
    CHECK(CorrectDraw(copy, target, &due, 350) == true);
    target.dead = true;
    CHECK_FALSE(CorrectDraw(copy, target, &due, 500));
}

TEST_CASE("Only a different temporary roll can change a placed base", "[copies][npc-choice][req:features/actors:E2]")
{
    const Appearance target{.base = 0x23abe, .name = "Wolf"};
    NativeActor actor;
    actor.npcBase = 0xff000f00;
    actor.looks.base = 0x23ab7;
    actor.looks.name = "Ice Wolf";
    CHECK(ChooseNpc(actor, target).pick == target.base);
    actor.npcBase = actor.looks.base;
    CHECK_FALSE(ChooseNpc(actor, target).pick);
    actor.npcBase = 0xff000f00;
    actor.looks.base = target.base;
    CHECK_FALSE(ChooseNpc(actor, target).pick);
    CHECK(ChooseNpc(actor, target).name == "Wolf");
    actor.looks.name = "wolf";
    CHECK(ChooseNpc(actor, target).name.empty());
    actor.looks.name = "Ice Wolf";
    CHECK(ChooseNpc(actor, {.base = 0xff000123}).name.empty());
    CHECK_FALSE(ChooseNpc(actor, {.base = 0xff000123}).pick);
}

TEST_CASE("A kneeling copy holds kNoBleedoutRecovery only for life state 8 and preserves a record-owned flag",
          "[copies][actor-state]")
{
    using Action = BleedoutAction;
    // Normal copy (flag initially clear): set on life 8, keep while kneeling, clear on stand-up, death or release.
    CHECK(DecideBleedoutHold(true, false, 0, false, false) == BleedoutHold{Action::Keep, false});
    CHECK(DecideBleedoutHold(true, false, 8, false, false) == BleedoutHold{Action::Set, true});
    CHECK(DecideBleedoutHold(true, false, 8, true, true) == BleedoutHold{Action::Keep, true});
    CHECK(DecideBleedoutHold(true, false, 8, false, true) == BleedoutHold{Action::Set, true});
    CHECK(DecideBleedoutHold(true, false, 0, true, true) == BleedoutHold{Action::Clear, false});
    CHECK(DecideBleedoutHold(true, true, 8, true, true) == BleedoutHold{Action::Clear, false});
    CHECK(DecideBleedoutHold(true, true, 0, true, true) == BleedoutHold{Action::Clear, false});
    CHECK(DecideBleedoutHold(false, false, 8, true, true) == BleedoutHold{Action::Clear, false});
    CHECK(DecideBleedoutHold(false, false, 8, false, true) == BleedoutHold{Action::Keep, false});

    // Essential down (life 7) is not widened; transitioning 8 -> 7 releases the life-8 hold.
    CHECK(DecideBleedoutHold(true, false, 7, false, false) == BleedoutHold{Action::Keep, false});
    CHECK(DecideBleedoutHold(true, false, 7, true, true) == BleedoutHold{Action::Clear, false});

    // An NPC that already had kNoBleedoutRecovery from its own record keeps it through every transition.
    CHECK(DecideBleedoutHold(true, false, 0, true, false) == BleedoutHold{Action::Keep, false});
    CHECK(DecideBleedoutHold(true, false, 8, true, false) == BleedoutHold{Action::Keep, false});
    CHECK(DecideBleedoutHold(true, false, 0, true, false) == BleedoutHold{Action::Keep, false});
    CHECK(DecideBleedoutHold(true, true, 0, true, false) == BleedoutHold{Action::Keep, false});
    CHECK(DecideBleedoutHold(false, false, 8, true, false) == BleedoutHold{Action::Keep, false});
}

TEST_CASE("A leveled base change defers Reload3D until an in-flight queued 3D load finishes",
          "[copies][npc-choice][req:features/actors:E2]")
{
    // No queued load and no 3D yet: future load will read the new base.
    CHECK(DecideBaseReload(false, false, false) == BaseReload::None);
    // 3D already attached with no queued load: Reload3D immediately unless disabled.
    CHECK(DecideBaseReload(true, false, false) == BaseReload::Now);
    CHECK(DecideBaseReload(true, false, true) == BaseReload::None);
    // QueuedCharacter already in flight (13057): Reload3D now would only bump priority and 13023 would still attach the
    // stale base's model/graph. Defer Reload3D until 13023/13022 removes the handle from TESQueuedHandles.
    CHECK(DecideBaseReload(false, true, false) == BaseReload::AfterLoad);
    CHECK(DecideBaseReload(true, true, false) == BaseReload::AfterLoad);
    CHECK(DecideBaseReload(false, true, true) == BaseReload::AfterLoad);
}

TEST_CASE("A departure follows the previous placed handle only, never a replacement or summon", "[copies]")
{
    const ActorSource source{{SubjectId{50}, LifeId{1}}, 50, 23};
    CHECK(ReadDeparture(source, false));
    CHECK_FALSE(ReadDeparture(source, true));
    CHECK_FALSE(ReadDeparture({source.body, 50, 0}, false));
    CHECK_FALSE(ReadDeparture({source.body, 51, 23}, false));
    const NpcDeparture moved{false, Location{SubjectId{12}, 108}};
    CHECK(LastKnownPlace(source.body, moved) == moved);
    CHECK_FALSE(LastKnownPlace(source.body, {true, moved.place}).place);
    CHECK_FALSE(LastKnownPlace({NpcSubject(0xff005555), LifeId{1}}, moved).place);
    CHECK_FALSE(LastKnownPlace(source.body, {false, Location{}}).place);
}

TEST_CASE("Furniture detaches graph physics before inserting bodies and restores it after removal",
          "[copies][ai][req:features/movement:E4]")
{
    using Step = FurnitureStep;
    FurnitureBodies bodies;
    CHECK(bodies.Steps({33, false}) == std::vector{Step::Detach, Step::Keyframe, Step::Layer, Step::Add});
    bodies = {33, false, false, true, true};
    CHECK(bodies.Steps({33, false}).empty());
    CHECK(bodies.Steps({}) == std::vector{Step::Remove, Step::Keyframe, Step::Attach});
    CHECK(bodies.Steps({8, true}) == std::vector{Step::Keyframe, Step::Layer, Step::Attach});
    bodies.dynamic = true;
    CHECK(bodies.Steps({33, false}) == std::vector{Step::Keyframe, Step::Layer});
    bodies.dynamic = false;
    bodies.ownGroup = false; // The layer matches, but these are still in the horse's group.
    CHECK(bodies.Steps({33, false}) == std::vector{Step::Keyframe, Step::Layer});

    // A cut-short ragdoll may already be out of the world with one limb still dynamic.
    bodies = {.dynamic = true};
    CHECK(bodies.Steps({}) == std::vector{Step::Keyframe});
    bodies.dynamic = false;
    CHECK(bodies.Steps({}).empty());
}

TEST_CASE("A seated body's native interaction owns it until the interruption clears",
          "[copies][ai][req:features/movement:E4]")
{
    CHECK(DecideFurniture(true, {.controller = 1}) == FurnitureWork::Sit);
    CHECK(DecideFurniture(false, {.controller = 1}) == FurnitureWork::Stand);
    CHECK(DecideFurniture(false, {}) == FurnitureWork::Unlink);
    CHECK(DecideFurniture(true, {.knocked = true}) == FurnitureWork::Fall);
    CHECK(DecideFurniture(false, {.dead = true}) == FurnitureWork::Fall);
    CHECK(DecideFurniture(false, {.mounted = true}) == FurnitureWork::Unlink);
    CHECK(DecideFurniture(true, {.paired = true}) == FurnitureWork::Unlink);
}

TEST_CASE("Pooled engine names ignore case but still require the full spelling",
          "[names][req:general/same-on-every-game:E5]")
{
    CHECK(SameName("GetPlayer", "getplayer"));
    CHECK(SameName("", ""));
    CHECK_FALSE(SameName("GetPlayer", "GetPlayers"));
    CHECK_FALSE(SameName("GetPlayer", "GetPlayed"));
    CHECK(NameKey("RegisterForSingleUpdate") == "registerforsingleupdate");
}

TEST_CASE("12769 keeps only a custom name still owned by the copy writer", "[names][copies]")
{
    const NameCache custom{false, false, -2};
    CHECK(custom.Keep(true));
    CHECK_FALSE(custom.Keep(false));
    CHECK_FALSE((NameCache{true, false, -2}.Keep(true)));
    CHECK_FALSE((NameCache{false, true, -2}.Keep(true)));
    CHECK_FALSE((NameCache{true, true, 1}.Keep(true)));
    CHECK_FALSE((NameCache{false, false, -1}.Keep(true)));
}

TEST_CASE("Only a live NPC with a mismatched package needs a fresh record", "[ai][records]")
{
    const ActorLife life{SubjectId{88}, LifeId{3}};
    Representation row{{PlayerId{7}, false, ActorReport{life}}};
    NativeActor seen{{WorldId{1}, life, 88, 1, 1, 1}, true};
    CHECK_FALSE(NeedsPackageRefresh(row, seen));
    seen.state.package = 0x5c84b; // A stale ExtraPackage when the owner has none.
    seen.process = false;
    CHECK_FALSE(NeedsPackageRefresh(row, seen));
    seen.process = true;
    seen.loading = true;
    CHECK_FALSE(NeedsPackageRefresh(row, seen));
    seen.loading = false;
    CHECK(NeedsPackageRefresh(row, seen));
    row.askedPackage = true;
    CHECK_FALSE(NeedsPackageRefresh(row, seen));
    row.askedPackage = false;
    seen.state.dead = true;
    CHECK_FALSE(NeedsPackageRefresh(row, seen));
    seen.state.dead = false;
    row.record.player = true;
    CHECK_FALSE(NeedsPackageRefresh(row, seen));
    row.record.player = false;
    seen.key.body.life = LifeId{4};
    CHECK_FALSE(NeedsPackageRefresh(row, seen));
}

TEST_CASE("A player copy drops items its owner took off while NPC copies keep theirs", "[copies][outfit]")
{
    constexpr ItemId sword{0x12EB7}, helmet{0x12E4D}, shield{0x12EB6}, bow{0x13985}, arrow{0x1397D};
    const std::map<ItemId, int32_t> carried{{sword, 2}, {helmet, 1}, {shield, 1}, {bow, 1}, {arrow, 1}};
    const std::vector<Garment> worn{{helmet, 1, true}, {shield, 1, true}};
    const Hands hands{.left = shield, .right = sword};

    CHECK(ExcessCopyItems(CopyKind::Placed, carried, worn, hands).empty());
    CHECK(ExcessCopyItems(CopyKind::Created, carried, worn, hands).empty());
    CHECK(ExcessCopyItems(CopyKind::Player, carried, worn, hands) ==
          std::vector<CopyDrop>{{sword, 1}, {arrow, 1}, {bow, 1}});

    // Dual-wielding two of the same weapon keeps both; taking one off drops one; taking both off drops both.
    const std::map<ItemId, int32_t> dual{{sword, 2}};
    CHECK(ExcessCopyItems(CopyKind::Player, dual, {}, {.left = sword, .right = sword}).empty());
    CHECK(ExcessCopyItems(CopyKind::Player, dual, {}, {.right = sword}) == std::vector<CopyDrop>{{sword, 1}});
    CHECK(ExcessCopyItems(CopyKind::Player, dual, {}, {}) == std::vector<CopyDrop>{{sword, 2}});

    // Two-handed weapon fills both hand fields on Hands while needing one carried item.
    CHECK(ExcessCopyItems(CopyKind::Player, {{bow, 1}, {sword, 1}}, {}, {.left = bow, .right = bow, .both = true}) ==
          std::vector<CopyDrop>{{sword, 1}});

    // Target garments and hands stay even while 38894 refuses to equip them.
    const std::vector<Garment> targetWorn{{helmet, 1, true}};
    const Hands targetHands{.left = sword, .right = sword};
    CHECK(ExcessCopyItems(CopyKind::Player, {{helmet, 1}, {sword, 2}, {arrow, 1}}, {}, {}, targetWorn, targetHands) ==
          std::vector<CopyDrop>{{arrow, 1}});

    // DecideBuild schedules Trim only for player copies with excess carried gear and leaves them renderable.
    constexpr ActorLife life{SubjectId{2}, LifeId{3}};
    const ActorKey key{WorldId{1}, life, 33, 4, 5, 6};
    ActorReport target{life};
    target.inventory = targetWorn;
    NativeActor seen{key, true};
    seen.inventory = targetWorn;
    seen.carried = {{helmet, 1}, {arrow, 1}};
    CHECK(DecideBuild(key.world, life, &target, key, seen, false, CopyKind::Player) == BuildStep::Trim);
    CHECK(DecideBuild(key.world, life, &target, key, seen, false, CopyKind::Placed) == BuildStep::Ready);
    CHECK(DecideBuild(key.world, life, &target, key, seen, false, CopyKind::Created) == BuildStep::Ready);
    CHECK(CanRender(BuildStep::Trim));
    CHECK(AfterBuild(BuildStep::Trim, BuildStep::Trim, key, key) == BuildWork::Sleep);
    seen.carried = {{helmet, 1}};
    CHECK(DecideBuild(key.world, life, &target, key, seen, false, CopyKind::Player) == BuildStep::Ready);
}

TEST_CASE("A copy's second counts running time, with one long frame capped",
          "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    FirstFrameClock clock{1000};
    clock = RunFirstFrame(clock, 1000);
    CHECK(clock.running == 0);
    clock = RunFirstFrame(clock, 2133);
    CHECK(clock.running == 100);
    CHECK(clock.checked == 2133);
    clock = RunFirstFrame(clock, 2149);
    CHECK(clock.running == 116);
    CHECK(HoldFirstFrame("build", 999));
    CHECK_FALSE(HoldFirstFrame("build", 1000));
    RestartFirstFrame(clock, 2200);
    clock = RunFirstFrame(clock, 2216);
    CHECK(clock.running == 16);
}

TEST_CASE("Only a player whose own game loads elsewhere holds the first-frame clock",
          "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    const FirstFrameClock bound{1000};
    // The owner still loads elsewhere: the clock waits for its first report here.
    auto clock = StartFirstFrame(bound, 4000, true, false, true);
    CHECK(clock.since == 4000);
    CHECK(clock.away == 4000);
    clock = StartFirstFrame(clock, 6000, true, false, true);
    CHECK(clock.since == 6000);
    CHECK(clock.awayMs == 2000);
    // Its first report here starts the deadline, which no later frame moves. The wait so far is kept.
    clock = StartFirstFrame(clock, 6017, true, false, false);
    CHECK(clock.since == 6000);
    CHECK_FALSE(clock.away);
    CHECK(clock.awayMs == 2000);
    // A second absence before the copy shows adds to the same wait.
    clock = StartFirstFrame(clock, 7000, true, false, true);
    clock = StartFirstFrame(clock, 7500, true, false, true);
    CHECK(clock.since == 7500);
    CHECK(clock.awayMs == 2500);
    // An NPC, a landed player and an owner reporting from here keep the clock from the model's binding.
    for (const auto& [player, landed, elsewhere] :
         {std::tuple{false, false, true}, std::tuple{true, true, true}, std::tuple{true, false, false}})
    {
        const auto kept = StartFirstFrame(bound, 4000, player, landed, elsewhere);
        CHECK(kept.since == 1000);
        CHECK_FALSE(kept.away);
        CHECK(kept.awayMs == 0);
    }
}
