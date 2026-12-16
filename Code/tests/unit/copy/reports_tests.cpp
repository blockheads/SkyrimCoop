#include <catch2/catch.hpp>
#include <copy/rules/Attributes.h>
#include <copy/rules/Reports.h>
#include <copy/rules/Showing.h>
using namespace Coop;

namespace
{
constexpr PlayerId kHost{1}, kGuest{2};
constexpr WorldId kWorld{4};
constexpr ActorLife kNpc{SubjectId{50}, LifeId{2}}, kOther{SubjectId{51}, LifeId{1}};
constexpr ActorKey kKey{kWorld, kNpc, 50, 7, 8, 9};

Representation Row(PlayerId aOwner, ActorLife aBody = kNpc)
{
    Representation row;
    row.record.owner = aOwner;
    row.record.actor.body = aBody;
    row.binding = kKey;
    row.ready = true;
    return row;
}

CopyView View(PlayerId aHere)
{
    CopyView view;
    view.world = kWorld;
    view.here = aHere;
    view.host = kHost;
    view.local = {SubjectId{60}, LifeId{1}};
    view.actors.emplace(kNpc.actor, Row(kHost));
    return view;
}

NativeActor Seen(uint32_t aPackage)
{
    NativeActor seen;
    seen.key = kKey;
    seen.process = true;
    seen.state.package = aPackage;
    return seen;
}
} // namespace

TEST_CASE("Only the owner reports an actor and only from a live source", "[copy-reports]")
{
    auto view = View(kHost);
    const ActorSource npc{kNpc, 50, 23};
    CHECK(ReportsActor(view, npc));
    CHECK(ReportedForm(npc) == 50);
    CHECK_FALSE(ReportsActor(View(kGuest), npc));
    CHECK_FALSE(ReportsActor(view, {kNpc, 50}));
    CHECK_FALSE(ReportsActor(view, {{kNpc.actor, LifeId{3}}, 50, 23}));
    CHECK_FALSE(ReportsActor(view, {kOther, 51, 24}));

    // This game's player has no handle to resolve.
    CHECK_FALSE(ReportsActor(view, {view.local}));
    view.actors.emplace(view.local.actor, Row(kHost, view.local));
    CHECK(ReportsActor(view, {view.local}));
    CHECK(ReportedForm({view.local}) == 0x14);
}

TEST_CASE("A new life is read whole once and then only where Skyrim wrote", "[copy-reports][values]")
{
    auto next = Row(kHost).record;
    const auto first = FirstValueRead(kHost, {}, next);
    REQUIRE(first);
    CHECK(first->mask == SharedValues(false));
    CHECK(first->skipDefaults);
    CHECK_FALSE(FirstValueRead(kGuest, {}, next));
    CHECK_FALSE(FirstValueRead(kHost, Row(kHost), next));
    next.player = true;
    const auto player = FirstValueRead(kHost, {}, next);
    REQUIRE(player);
    CHECK(player->mask == SharedValues(true));
    CHECK_FALSE(player->skipDefaults);

    AttributeMask skill, speed;
    skill.set(6);
    speed.set(30);
    CHECK_FALSE(NextValueRead(nullptr, nullptr, false));
    CHECK_FALSE(NextValueRead(nullptr, &skill, true));
    const auto written = NextValueRead(nullptr, &skill, false);
    REQUIRE(written);
    CHECK(written->mask == skill);
    CHECK_FALSE(written->skipDefaults);
    // A read that failed keeps its own terms and takes the new write along.
    const ValueRead missed{speed, true};
    const auto both = NextValueRead(&missed, &skill, false);
    REQUIRE(both);
    CHECK(both->mask == (skill | speed));
    CHECK(both->skipDefaults);
}

TEST_CASE("Ranks are read for a new life or a native change and sent only when they differ", "[copy-reports][factions]")
{
    const ActorFactions sent{kNpc, {{3, 1}}};
    CHECK(ReadsFactions(nullptr, kNpc, false));
    CHECK_FALSE(ReadsFactions(&sent, kNpc, false));
    CHECK(ReadsFactions(&sent, kNpc, true));
    CHECK(ReadsFactions(&sent, {kNpc.actor, LifeId{3}}, false));
    CHECK(SendsFactions(nullptr, sent));
    CHECK_FALSE(SendsFactions(&sent, sent));
    CHECK(SendsFactions(&sent, {kNpc, {{3, 2}}}));
    CHECK(SendsFactions(&sent, {{kNpc.actor, LifeId{3}}, {{3, 1}}}));
}

TEST_CASE("Every game samples its player ten times a second and only the host counts NPCs", "[copy-reports]")
{
    const auto step = DecideCapture(View(kHost), true, 500, 500);
    CHECK(step.read);
    CHECK(step.census);
    CHECK(step.due == 600);
    CHECK_FALSE(DecideCapture(View(kGuest), true, 500, 500).census);
    for (const auto& held : {DecideCapture(View(kHost), false, 500, 400), DecideCapture(View(kHost), true, 399, 400)})
    {
        CHECK_FALSE(held.read);
        CHECK_FALSE(held.census);
        CHECK(held.due == 400);
    }
}

TEST_CASE("A guest's own population is hidden once after its first life and open input", "[copy-reports][population]")
{
    using enum PopulationStage;
    CHECK(AfterPlayerLife(Waiting, View(kGuest)) == Adopting);
    CHECK(AfterPlayerLife(Waiting, View(kHost)) == Waiting);
    CHECK(AfterPlayerLife(Active, View(kGuest)) == Active);
    CHECK_FALSE(HidesPopulation(Adopting, false));
    CHECK(HidesPopulation(Adopting, true));
    CHECK_FALSE(HidesPopulation(Waiting, true));
    CHECK_FALSE(HidesPopulation(Active, true));
}

TEST_CASE("The first census carries on every announced NPC and no player", "[copy-reports][population]")
{
    auto view = View(kHost);
    auto player = Row(kGuest, kOther);
    player.record.player = true;
    view.actors.emplace(kOther.actor, player);
    const auto known = AnnouncedNpcs(PopulationStage::Waiting, view);
    REQUIRE(known.size() == 1);
    CHECK(known.at(kNpc.actor).source.body == kNpc);
    CHECK(AnnouncedNpcs(PopulationStage::Active, view).empty());
}

TEST_CASE("A glance belongs to the same living NPC that was sampled", "[copy-reports][population]")
{
    const NpcObservation seen{50, 23, ActorReport{}};
    const ActorLook look{kNpc, {.marker = 9}};
    Resident known{{kNpc, 50, 23}, {}, true};
    REQUIRE(CensusGaze(seen, &look, &known));
    CHECK(CensusGaze(seen, &look, &known)->marker == 9);
    CHECK(LivingTeammate(known));
    CHECK_FALSE(CensusGaze({50, 23}, &look, &known));
    CHECK_FALSE(CensusGaze({50, 24, ActorReport{}}, &look, &known));
    CHECK_FALSE(CensusGaze(seen, nullptr, &known));
    CHECK_FALSE(CensusGaze(seen, &look, nullptr));
    const ActorLook stale{{kNpc.actor, LifeId{1}}, {}};
    CHECK_FALSE(CensusGaze(seen, &stale, &known));
    known.report.state.dead = true;
    CHECK_FALSE(CensusGaze(seen, &look, &known));
    CHECK_FALSE(LivingTeammate(known));
    CHECK_FALSE(LivingTeammate({{kNpc, 50, 23}, {}, false}));
}

TEST_CASE("Disabled actors and copies leave the host's census", "[copy-reports][population]")
{
    const std::map<SubjectId, Resident> before{{kNpc.actor, {{kNpc, 50, 23}, {}}}};
    std::vector<NpcObservation> seen{{50, 23}};
    CHECK(ComparePopulation(View(kHost), before, seen).retired.empty());
    seen.front().disabled = true;
    CHECK(ComparePopulation(View(kHost), before, seen).retired == std::vector{kNpc});
    seen.front() = {50, 23};
    seen.front().copy = true;
    CHECK(ComparePopulation(View(kHost), before, seen).retired == std::vector{kNpc});
}

TEST_CASE("An arrival image replaces the reports and a guest alone is told its life", "[copy-reports][join]")
{
    CHECK(DecideJoin(kHost, kGuest, false).records);
    CHECK_FALSE(DecideJoin(kHost, kGuest, true).records);
    CHECK(DecideJoin(kHost, kGuest, true).ownLife);
    CHECK_FALSE(DecideJoin(kHost, kHost, false).ownLife);
}

TEST_CASE("The host takes values and ranks only for an actor it has a report for", "[copy-reports][values]")
{
    const ActorRole role{kNpc, kHost, false, true};
    const auto record = Row(kHost).record;
    const AttributeChanges values{kNpc, {{30, {1, 0, 0, 0}}}};
    const ActorFactions ranks{kNpc, {{3, 1}}};
    CHECK(AcceptValues(kHost, &role, &record, values));
    CHECK_FALSE(AcceptValues(kHost, &role, nullptr, values));
    CHECK_FALSE(AcceptValues(kGuest, &role, &record, values));
    CHECK(AcceptFactions(kHost, &role, &record, ranks));
    CHECK_FALSE(AcceptFactions(kHost, &role, nullptr, ranks));
    CHECK_FALSE(AcceptFactions(kGuest, &role, &record, ranks));
}

TEST_CASE("A new body takes every value once it is ready and out of a pair", "[copy-showing][values]")
{
    auto row = Row(kHost);
    CopyValues values;
    auto work = DecideValueWork(&row, values, {});
    CHECK(work.write);
    CHECK(work.pending.all());
    work = DecideValueWork(&row, values, {&kNpc, 1});
    CHECK_FALSE(work.write);
    CHECK(work.pending.all());
    values.installed = kKey;
    CHECK_FALSE(DecideValueWork(&row, values, {}).write);
    values.pending.set(30);
    work = DecideValueWork(&row, values, {});
    CHECK(work.write);
    CHECK(work.pending.count() == 1);
    row.ready = false;
    CHECK_FALSE(DecideValueWork(&row, values, {}).write);
    row = Row(kHost);
    row.binding.reset();
    CHECK_FALSE(DecideValueWork(&row, values, {}).write);
    CHECK_FALSE(DecideValueWork(nullptr, values, {}).write);

    AttributeMask skill, speed;
    skill.set(6);
    speed.set(30);
    CHECK(InvalidatesTraining(true, skill));
    CHECK_FALSE(InvalidatesTraining(false, skill));
    CHECK_FALSE(InvalidatesTraining(true, speed));
}

TEST_CASE("Installed ranks stand until Skyrim changes them or the body is replaced", "[copy-showing][factions]")
{
    auto row = Row(kHost);
    CHECK(DecideFactionWork(&row, {}, {}, {}).write);
    CHECK_FALSE(DecideFactionWork(&row, kKey, {}, {}).write);
    auto work = DecideFactionWork(&row, kKey, {kKey.form}, {});
    CHECK(work.forget);
    CHECK(work.write);
    // The change is remembered although a pair or an unready body must wait.
    work = DecideFactionWork(&row, kKey, {kKey.form}, {&kNpc, 1});
    CHECK(work.forget);
    CHECK_FALSE(work.write);
    row.ready = false;
    CHECK_FALSE(DecideFactionWork(&row, {}, {}, {}).write);
    CHECK_FALSE(DecideFactionWork(nullptr, {}, {}, {}).write);
}

TEST_CASE("A new model waits for the last update it was sent before its first pose", "[copy-showing][pose]")
{
    const GraphStreamId stream{kNpc, 3};
    GraphRun run;
    run.first.stream = stream;
    run.inputs = {{GraphOperation::Update, 100}, {GraphOperation::Update, 120}, {GraphOperation::Event}};
    auto cutoff = FollowRun({}, run);
    CHECK(cutoff.stream == stream);
    CHECK(cutoff.tick == 120);
    // Once a job has finished, a walking actor no longer moves its own finish line.
    cutoff.installed = true;
    run.inputs = {{GraphOperation::Update, 140}};
    CHECK(FollowRun(cutoff, run).tick == 120);
    run.first.stream.generation = 4;
    CHECK(FollowRun(cutoff, run).tick == 140);
    CHECK_FALSE(FollowRun(cutoff, run).installed);

    const GraphTime played{kKey, 110};
    const auto check = CheckPose(kKey, false, &cutoff, {&played, 1});
    CHECK(check.point == 120);
    CHECK(check.through == 110);
    CHECK_FALSE(CheckPose(kKey, true, &cutoff, {&played, 1}).point);
    CHECK_FALSE(CheckPose(kKey, false, nullptr, {&played, 1}).point);
    const PoseCutoff other{{kOther, 3}, 120};
    CHECK_FALSE(CheckPose(kKey, false, &other, {&played, 1}).point);
    CHECK_FALSE(CheckPose(kKey, false, &cutoff, {}).through);

    auto record = Row(kHost).record;
    CHECK_FALSE(SkipsPlacement(record));
    record.actor.state.dead = true;
    CHECK(SkipsPlacement(record));
    record.player = true;
    CHECK_FALSE(SkipsPlacement(record));
}

TEST_CASE("A corpse leaves its seat and a living worker can return to it", "[copy-showing][furniture]")
{
    ActorCondition state;
    state.seated = true;
    state.biped.layer = 8;
    CHECK(ReportedSeat(state).seated);
    CHECK(ReportedSeat(state).biped.layer == 8);
    state.dead = true;
    CHECK_FALSE(ReportedSeat(state).seated);
    CHECK(ReportedSeat(state).biped == BipedState{});

    CHECK(ReleasesSeat(FurnitureWork::Stand, false, false));
    CHECK(ReleasesSeat(FurnitureWork::Fall, true, true));
    CHECK_FALSE(ReleasesSeat(FurnitureWork::Fall, false, true));
    CHECK_FALSE(ReleasesSeat(FurnitureWork::Fall, true, false));
    CHECK_FALSE(ReleasesSeat(FurnitureWork::Unlink, true, true));
    CHECK_FALSE(ReleasesSeat(FurnitureWork::Sit, true, true));
}

TEST_CASE("A refused package is asked for once and a match allows another question", "[copy-showing][package]")
{
    auto row = Row(kHost);
    row.record.actor.state.package = 5;
    CHECK(DecidePackage(BuildStep::State, row, Seen(5), true) == PackageStep::Rearm);
    CHECK(DecidePackage(BuildStep::State, row, Seen(6), true) == PackageStep::Refresh);
    CHECK(DecidePackage(BuildStep::State, row, Seen(6), false) == PackageStep::Keep);
    CHECK(DecidePackage(BuildStep::Hands, row, Seen(6), true) == PackageStep::Keep);
    CHECK(DecidePackage(BuildStep::State, row, {}, true) == PackageStep::Keep);
    row.askedPackage = true;
    CHECK(DecidePackage(BuildStep::State, row, Seen(6), true) == PackageStep::Keep);
}

TEST_CASE("A pair finishes before its actors are built or retired", "[copy-showing][kill-move]")
{
    const std::span<const ActorLife> here{&kNpc, 1}, none;
    CHECK(DelaysRetirement(kNpc, here, none, none));
    CHECK(DelaysRetirement(kNpc, none, here, none));
    CHECK(DelaysRetirement(kNpc, none, none, here));
    CHECK_FALSE(DelaysRetirement(kOther, here, here, here));
    CHECK(DecidePending(kNpc, true, here) == PendingWork::Wait);
    CHECK(DecidePending(kNpc, false, here) == PendingWork::Wait);
    CHECK(DecidePending(kNpc, true, none) == PendingWork::Observe);
    CHECK(DecidePending(kNpc, false, none) == PendingWork::Build);
}

TEST_CASE("A blocked removal is retried when its own registration moves on", "[copy-showing][lifetime]")
{
    const auto view = View(kGuest);
    const auto row = Row(kHost);
    auto next = kKey;
    ++next.registration;
    const RegistrationChange change{kKey, next};
    CHECK(DecideChange(view, &row, &kKey, change) == ChangeStep::RetireAgain);
    CHECK(DecideChange(view, nullptr, &kKey, change) == ChangeStep::RetireAgain);
    CHECK(DecideChange(view, &row, &next, change) == ChangeStep::Rebind);
    CHECK(DecideChange(view, &row, nullptr, change) == ChangeStep::Rebind);
    CHECK(DecideChange(view, nullptr, nullptr, change) == ChangeStep::Ignore);
    // The owner's actor is not a copy, whatever happens to its registration.
    const auto mine = Row(kGuest);
    CHECK(DecideChange(view, &mine, nullptr, change) == ChangeStep::Ignore);
}

TEST_CASE("An NPC's copy changes its template and loses its ranks with the old base", "[copy-showing][appearance]")
{
    NativeActor seen;
    seen.npcBase = 0xff000010;
    seen.looks.base = 40;
    const Appearance want{.base = 41};
    const auto choice = ChooseTemplate(seen, want);
    REQUIRE(choice);
    CHECK(choice->pick == 41);
    seen.npcBase = 0;
    CHECK_FALSE(ChooseTemplate(seen, want));
    CHECK(ClearsRanks(BuildStep::Appearance));
    CHECK_FALSE(ClearsRanks(BuildStep::Paint));
    CHECK_FALSE(ClearsRanks(BuildStep::State));
}
