#include <catch2/catch.hpp>
#include <tools/rules/Requests.h>
#include <tools/rules/Spawning.h>

using namespace Coop;

namespace
{
constexpr ActorLife body{SubjectId{0x20}, LifeId{3}};
const PartyProfile member{.body = body, .name = "Lydia"};
} // namespace

TEST_CASE("Party reports need an entered member and pause between copies", "[tools][report]")
{
    CHECK(DecidePartyReport(&member, false, "stuck door", 100, 0) == ReportStep::Publish);
    CHECK(DecidePartyReport(&member, false, "stuck door", 100, 101) == ReportStep::Wait);
    CHECK(DecidePartyReport(&member, true, "stuck door", 100, 0) == ReportStep::Ignore);
    CHECK(DecidePartyReport(nullptr, false, "stuck door", 100, 0) == ReportStep::Ignore);
    CHECK(DecidePartyReport(&member, false, "  ", 100, 101) == ReportStep::Ignore);
    CHECK(KeepsReport({ActionId{4}, "Lydia", "stuck door"}));
    CHECK_FALSE(KeepsReport({{}, "Lydia", "stuck door"}));
    CHECK_FALSE(KeepsReport({ActionId{4}, "", "stuck door"}));
}

TEST_CASE("A developer command needs the sender's living character and goes where it runs", "[tools][dev-commands]")
{
    CHECK(DecideDeveloper(&member, false, body, "/heal") == DeveloperStep::Everyone);
    CHECK(DecideDeveloper(&member, false, body, "/killall") == DeveloperStep::Host);
    CHECK(DecideDeveloper(&member, true, body, "/heal") == DeveloperStep::Ignore);
    CHECK(DecideDeveloper(&member, false, {body.actor, LifeId{4}}, "/heal") == DeveloperStep::Ignore);
    CHECK(DecideDeveloper(&member, false, body, "hello") == DeveloperStep::Ignore);
    auto dead = member;
    dead.alive = false;
    CHECK(DecideDeveloper(&dead, false, body, "/heal") == DeveloperStep::Ignore);
    CHECK_FALSE(RunsHere({Dev::Kind::KillAll}, false));
    CHECK(RunsHere({Dev::Kind::KillAll}, true));
    CHECK(RunsHere({Dev::Kind::Heal}, false));
}

TEST_CASE("A player without a living character can only chat", "[tools][chat]")
{
    auto dead = member;
    dead.alive = false;
    CHECK(OnlyChats(false, &dead));
    CHECK(OnlyChats(true, &member));
    CHECK_FALSE(OnlyChats(false, &member));
    CHECK_FALSE(OnlyChats(false, nullptr));
    CHECK(ForCharacter({ChatAction::Developer, "/heal"}, &member).action == ChatAction::Developer);
    CHECK(ForCharacter({ChatAction::Developer, "/heal"}, nullptr).action == ChatAction::Notify);
    CHECK(ForCharacter({ChatAction::Say, "hi"}, nullptr).action == ChatAction::Say);
    CHECK(AnnouncesJoin(false, true));
    CHECK_FALSE(AnnouncesJoin(false, false));
}

TEST_CASE("A spawn needs the typer's current body", "[tools][dev-commands]")
{
    Representation row;
    row.record.player = true;
    row.binding = ActorKey{.body = body};
    const ActorLife local{SubjectId{0x14}, LifeId{1}};
    CHECK(DecideSpawn(local, local, nullptr) == SpawnPlace::Local);
    CHECK(DecideSpawn(body, local, &row) == SpawnPlace::Copy);
    CHECK(DecideSpawn({body.actor, LifeId{4}}, local, &row) == SpawnPlace::Nowhere);
    row.record.player = false;
    CHECK(DecideSpawn(body, local, &row) == SpawnPlace::Nowhere);
}

TEST_CASE("Developer kills spare the party and unwilling victims", "[tools][dev-commands]")
{
    CHECK(HostileFacts{.hostile = true}.EndDeferredKill());
    CHECK_FALSE(HostileFacts{}.EndDeferredKill());
    CHECK_FALSE(HostileFacts{.player = true}.ReadHostility());
    CHECK_FALSE(HostileFacts{.copy = true, .hostile = true}.EndDeferredKill());
    CHECK_FALSE(HostileFacts{.dead = true, .hostile = true}.EndDeferredKill());
    CHECK(HostileFacts::Finish(false, false));
    CHECK_FALSE(HostileFacts::Finish(true, false));
    CHECK_FALSE(HostileFacts::Finish(false, true));
    CHECK_FALSE(KillMoveFacts{.dead = true}.ReadPermission());
    CHECK_FALSE(KillMoveFacts{.dead = true, .allowed = true}.ReadCombat());
    CHECK_FALSE(KillMoveFacts{}.ReadCombat());
    CHECK(Dev::CanKillMove({.allowed = true}));
    CHECK_FALSE(Dev::CanKillMove({}));
    CHECK_FALSE(Dev::CanKillMove({.allowed = true, .inCombat = true}));
    CHECK(Dev::CanKillMove({.allowed = true, .inCombat = true, .engaging = true}));
    CHECK_FALSE(Dev::DropsOldestRoll(63));
    CHECK(Dev::DropsOldestRoll(64));
}
