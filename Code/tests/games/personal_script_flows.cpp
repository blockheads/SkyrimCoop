#include <algorithm>
#include <fake/FakeScripts.h>
#include <fake/RewardGames.h>
#include <join/rules/Personal.h>
#include <scripts/rules/Body.h>
#include <scripts/rules/Invocation.h>
#include <utility>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr uint32_t cure = 0x5c625;
const BodyMethod change{kVampireQuest, "PlayerVampireQuestScript", "VampireChange", {{ArgumentKind::Player}}};
const BodyMethod feed{kVampireQuest, "PlayerVampireQuestScript", "VampireFeed", {}};
const BodyMethod falion{kVampireQuest, "PlayerVampireQuestScript", "VampireCure", {{ArgumentKind::Player}}};
constexpr uint32_t vampire = 0xed06d, firstPower = 0x2e1c3, secondPower = 0x2e1c4;
constexpr uint32_t nord = 0x13746, khajiit = 0x13745, nordVampire = 0x88794, khajiitVampire = 0x88845;
constexpr uint64_t quest = 0xffff000eafd5, disease = 0x2001200000014;

// The few statements from PlayerVampireQuestScript exercised below. The VM belongs to each game.
// Routing, timer ownership, actor reports, records, wire, arrival and the journal use production code.
struct Body
{
    RewardPlayer& player;
    CharacterSheet& Sheet() const
    {
        return player.save.sheet.value();
    }
    void Race(uint32_t aRace)
    {
        auto report = Dressed(player.profile.body);
        report.looks.race = aRace;
        player.copies.player = report;
        player.game.Actors().Report(report);
    }
    bool Has(uint32_t aSpell) const
    {
        const auto& spells = Sheet().spells;
        return std::ranges::find(spells, aSpell) != spells.end();
    }
    void Run(const BodyMethod& aAction)
    {
        const auto vm = player.game.ScriptInput();
        const auto self = vm->Native(11, quest).cause;
        REQUIRE(self.personal);
        REQUIRE(self.line.character == player.profile.body);
        auto& sheet = Sheet();
        auto& state = sheet.personal.vampire;
        if (aAction == falion)
        {
            if (state.cureRace)
                Race(state.cureRace);
            std::erase(sheet.spells, firstPower);
            std::erase(sheet.spells, secondPower);
            state = {};
        }
        else
        {
            if (aAction == change)
            {
                const auto race = player.copies.player->looks.race;
                state.cureRace = race;
                Race(race == khajiit ? khajiitVampire : nordVampire);
            }
            if (!Has(firstPower))
                sheet.spells.push_back(firstPower);
            state.stage = 1;
            state.days = 0;
            std::erase(sheet.spells, secondPower);
        }
        sheet.personal.counters[vampire] = state.stage ? 1.f : 0.f;
        player.save.hungerHours = Personal::Feeding(state, player.save.daysPassed).interval;
        vm->Registered(quest, RegistrationFor(state.stage ? "RegisterForUpdateGameTime" : "UnregisterForUpdateGameTime"),
                       self);
    }
    void Turn()
    {
        const auto vm = player.game.ScriptInput();
        const auto cause = vm->Event({disease, "OnEffectStart"}, {});
        REQUIRE(cause);
        REQUIRE(vm->InvokeBody(*cause, change));
        Run(change);
    }
    void Hunger()
    {
        if (player.save.hungerHours <= 0.f)
            return;
        const auto vm = player.game.ScriptInput();
        const auto event = vm->Event({quest, "OnUpdateGameTime"}, {});
        REQUIRE(event);
        REQUIRE(event->personal);
        REQUIRE(event->timer);
        vm->Query(41, event, quest, {}, "OnUpdateGameTime");
        vm->Start(41, 42);
        REQUIRE(vm->Native(42, 0).cause.line.character == player.profile.body);
        auto& state = Sheet().personal.vampire;
        REQUIRE(state.stage == 1);
        ++state.stage;
        ++state.days;
        std::erase(Sheet().spells, firstPower);
        Sheet().spells.push_back(secondPower);
        vm->End(42);
    }
};

struct VampireVisit
{
    FakeScripts native;
    RewardGames games{nullptr, nullptr, &native};
    Body host{games.home}, guest{games.away};

    VampireVisit()
    {
        games.Start();
        host.Race(nord);
        host.Sheet().personal.counters[vampire] = 0;
        games.away.profile.sheet->personal.counters[vampire] = 0;
    }
    void Join()
    {
        games.away.save.inheritedSheet = host.Sheet();
        games.Join(games.away);
        guest.Race(khajiit);
        games.Frame(12);
        REQUIRE(games.home.copies.actors.at(second.actor).looks.race == khajiit);
    }
    void Deliver(const BodyMethod& aAction)
    {
        games.Frame(5);
        REQUIRE(native.actions == std::vector{aAction});
        guest.Run(native.actions.front());
        native.actions.clear();
        games.Frame(10);
        CHECK(native.actions.empty());
    }
};
} // namespace

TEST_CASE_METHOD(VampireVisit, "The guest alone turns and hungers, the feeder eats and Falion cures each player's own race",
                 "[vampirism][system-quests][req:party/each-players-own:R9][req:party/the-partys:R2]")
{
    Join();
    guest.Turn();
    games.Frame(12);
    const auto vm = games.host.ScriptInput();
    CHECK(vm->BodyQuest(quest));
    CHECK_FALSE(games.away.game.JournalInput()->Shared(kVampireQuest));
    CHECK(games.away.game.JournalInput()->Shared(0x5c625));
    CHECK(games.host.JournalInput()->Shared(0x5c625));
    CHECK(games.home.copies.actors.at(second.actor).looks.race == khajiitVampire);
    CHECK(games.home.copies.player->looks.race == nord);
    CHECK(guest.Has(firstPower));
    CHECK_FALSE(host.Has(firstPower));
    CHECK(host.Sheet().personal.vampire.stage == 0);
    CHECK(host.Sheet().personal.counters.at(vampire) == 0);
    CHECK(guest.Sheet().personal.counters.at(vampire) == 1);

    guest.Hunger();
    host.Hunger();
    CHECK_FALSE(guest.Has(firstPower));
    CHECK(guest.Has(secondPower));
    CHECK_FALSE(host.Has(secondPower));
    // The host's feed fragment receives the guest copy as its doer, then waits before calling the quest.
    const auto copy = games.home.copies.actors.at(second.actor).key.form;
    const std::array args{copy};
    vm->Query(1, {}, 0xffff000cf02c, args);
    vm->Start(1, 2);
    games.Frame();
    CHECK_FALSE(vm->InvokeBody(vm->Native(2, 0xffff000cf02c).cause, feed));
    vm->End(2);
    Deliver(feed);
    CHECK(guest.Has(firstPower));
    CHECK_FALSE(guest.Has(secondPower));
    CHECK(guest.Sheet().personal.vampire.stage == 1);
    CHECK(host.Sheet().personal.vampire.stage == 0);

    if (GENERATE(false, true))
    {
        host.Turn();
        CHECK(games.home.copies.player->looks.race == nordVampire);
        host.Hunger();
    }
    REQUIRE(vm->InvokeBody({world}, falion));
    host.Run(falion);
    Deliver(falion);
    CHECK(games.away.copies.player->looks.race == khajiit);
    CHECK(games.home.copies.actors.at(second.actor).looks.race == khajiit);
    CHECK(games.home.copies.player->looks.race == nord);
    for (const auto& owner : {guest, host})
    {
        CHECK(owner.Sheet().personal.vampire.stage == 0);
        CHECK(owner.Sheet().personal.counters.at(vampire) == 0);
        CHECK_FALSE(owner.Has(firstPower));
        CHECK_FALSE(owner.Has(secondPower));
        CHECK(owner.player.save.hungerHours == 0);
    }
}

TEST_CASE_METHOD(VampireVisit, "A returning vampire keeps the guest record's race, hunger interval and elapsed days",
                 "[vampirism][system-quests][join][req:party/each-players-own:R9]")
{
    Join();
    guest.Turn();
    guest.Sheet().personal.vampire.days = 0.75f;
    games.away.game.ReportCharacter(guestId, second, guest.Sheet());
    games.Frame(6);
    const auto kept = games.host.PlayingCharacter(ben);
    REQUIRE(kept);
    REQUIRE(kept->sheet);
    CHECK(kept->sheet->personal.vampire == VampireState{1, khajiit, 0.75f});
    host.Turn();
    host.Hunger();
    games.host.Leave(ben);
    games.guests.erase(ben);
    games.Frame(6);
    RewardPlayer back{cy, third, guestId, 202};
    back.profile.lastWorld = kept->lastWorld;
    back.save.inheritedSheet = host.Sheet();
    back.save.daysPassed = 124;
    games.Join(back);
    Body returned{back};
    REQUIRE(returned.Sheet().personal.vampire == VampireState{1, khajiit, 0.75f});
    CHECK(returned.Sheet().personal.counters.at(vampire) == 1);
    CHECK(back.save.hungerHours == 12);
    CHECK(back.save.lastFeed == 123.25f);
    CHECK_FALSE(back.game.JournalInput()->Shared(kVampireQuest));
    REQUIRE(returned.Has(firstPower));
    REQUIRE_FALSE(returned.Has(secondPower));
    returned.Hunger();
    CHECK_FALSE(returned.Has(firstPower));
    CHECK(returned.Has(secondPower));
    CHECK(host.Sheet().personal.vampire == VampireState{2, nord, 1});
}

TEST_CASE_METHOD(VampireVisit, "A first visit clears the host save's vampire quest and hunger registration",
                 "[vampirism][system-quests][join][req:party/each-players-own:R9]")
{
    host.Turn();
    games.away.save.hungerHours = 12;
    Join();
    CHECK_FALSE(games.away.game.JournalInput()->Shared(kVampireQuest));
    guest.Hunger();
    CHECK(guest.Sheet().personal.vampire == VampireState{});
    CHECK(guest.Sheet().personal.counters.at(vampire) == 0);
    CHECK(games.away.save.hungerHours == 0);
    CHECK_FALSE(guest.Has(firstPower));
    CHECK_FALSE(guest.Has(secondPower));
    CHECK(host.Sheet().personal.vampire.stage == 1);
    CHECK(host.Has(firstPower));
    CHECK(games.home.save.hungerHours == 12);
}

TEST_CASE("A guest joins with an already running Dawnguard quest and receives its player alias updates",
          "[scripts][system-quests][req:party/each-players-own:R9]")
{
    constexpr uint32_t lord = 0x050071d0; // This guest installed the master in a different slot from the fragment ID.
    constexpr uint64_t alias = (uint64_t{3} << 32) | lord;
    FakeScripts device;
    device.installed = {{lord, "DLC1PlayerVampireQuest"}, {cure, "VC01"}};
    RewardGames games{nullptr, nullptr, &device};
    games.Start();
    games.Join(games.away);
    const auto vm = games.away.game.ScriptInput();
    CHECK_FALSE(games.away.game.JournalInput()->Shared(lord));
    CHECK(games.away.game.JournalInput()->Shared(cure));
    CHECK_FALSE(vm->Event({(uint64_t{3} << 32) | cure, "OnLocationChange"}, {}));
    const auto event = vm->Event({alias, "OnLocationChange"}, {});
    REQUIRE(event);
    vm->Query(1, event, alias, {}, "OnLocationChange");
    vm->Start(1, 2);
    games.Frame(3);
    const auto owner = vm->Native(2, alias).cause;
    REQUIRE(owner.personal);
    CHECK(owner.line.character == second);
    vm->Registered(alias, RegistrationFor("RegisterForUpdate"), owner);
    vm->End(2);
    for (int i = 0; i < 2; ++i)
    {
        games.Frame();
        const auto tick = vm->Event({alias, "OnUpdate"}, {});
        REQUIRE(tick);
        CHECK(tick->personal);
        CHECK(tick->timer);
        CHECK(tick->line.character == second);
    }
}
