#include <Messages/WorldMessages.h>
#include <Wire/NotifyMessageFactory.h>
#include <algorithm>
#include <copy/rules/Population.h>
#include <fake/ActorGames.h>
#include <fake/FakeHolders.h>
#include <fake/FakeQuests.h>
#include <fake/FakeSave.h>
#include <fake/FakeScripts.h>
#include <fake/FakeWorld.h>
#include <fake/FixtureGame.h>
#include <fake/TransportGames.h>
#include <game/GameInput.h>
#include <party/rules/Ownership.h>
#include <quests/rules/Journal.h>
#include <world/rules/Console.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr uint32_t lute = 0xd93fa, radiant = 0x25230, localNeeds = 0xfe000251;
constexpr JournalNotice firstItem{lute, 15, 2}, nextItem{lute, 20, 7}, shown{lute, 20, 1, true};
constexpr uint32_t arrival = 10;
const ObservedStory enters{{arrival, StorySource::Arrival,
                            {StoryField::Handle, StoryField::Location, StoryField::Location}},
                           {8, 0x18a55, 0x18a56}};

struct JournalGames
{
    FakeInventory a, b, c;
    FakeCopies hosts, guests;
    FakeHolders local{a}, remote{b};
    FakeScripts scripts, guestScripts{{{localNeeds, {"LocalNeeds", true}}}};
    FakeQuests home, away, late;
    FixtureGame host{world, ana, ana, first,
                     {.inventory = a, .copies = &hosts, .holders = &local, .scripts = &scripts, .quests = &home}};
    Game guest{world, ben, ana, second,
               {.inventory = b, .copies = &guests, .holders = &remote, .scripts = &guestScripts, .quests = &away}};
    Game observer{world, cy, ana, third, {.inventory = c, .quests = &late}};
    uint64_t now{1000};
    bool joined{};

    JournalGames()
    {
        REQUIRE(host.Join(ana, {first}));
        REQUIRE(host.Join(ben, {second}));
        guests.player = Dressed(second);
        for (auto* port : {&home, &away, &late})
        {
            port->records[lute] = {lute};
            port->records[radiant] = {radiant};
        }
        home.schemas[arrival] = enters.schema;
        away.handles[8] = {0x14, true};
    }
    void Frame(int aCount = 8)
    {
        for (int i = 0; i < aCount; ++i)
        {
            now += 50;
            for (auto& packet : guest.Outgoing())
                host.Bind(ben).Receive(std::move(packet.bytes));
            if (joined)
                for (auto& packet : observer.Outgoing())
                    host.Bind(cy).Receive(std::move(packet.bytes));
            host.UpdateAt(now);
            for (auto& packet : host.Outgoing())
                (packet.destination == ben ? guest : observer).Bind(ana).Receive(std::move(packet.bytes));
            guest.UpdateAt(now);
            if (joined)
                observer.UpdateAt(now);
            host.BetweenFrames();
            guest.BetweenFrames();
            if (joined)
                observer.BetweenFrames();
        }
    }
    void Join()
    {
        REQUIRE(host.Join(cy, {third}));
        joined = true;
    }
};
} // namespace

TEST_CASE("A native save covers an old journal while transfer catches repeats and a reset quietly",
          "[world][quests][join][req:party/the-partys:R1][req:general/arriving-later:R5]")
{
    FakeInventory a, b;
    FakeCopies hosts, guests;
    FakeSave writer{a, hosts}, reader{b, guests};
    FakeQuests home, away;
    FixtureGame host{world, ana, ana, first, {.inventory = a, .copies = &hosts, .saves = &writer, .quests = &home}};
    Game guest{world, ben, ana, second, {.inventory = b, .copies = &guests, .saves = &reader, .quests = &away}};
    REQUIRE(host.Join(ana, {first}));
    uint64_t now = 1000;
    size_t bytes{}, rows{}, entries{};
    const auto frame = [&] {
        now += 50;
        for (auto& packet : guest.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
        host.UpdateAt(now);
        for (auto& packet : host.Outgoing())
        {
            Wire::Buffer::Reader in(packet.bytes);
            WorldId stamp{};
            Wire::Read(in, stamp);
            const auto message = NotifyMessageFactory{}.Extract(in);
            REQUIRE(message);
            if (const auto* page = MessageAs<NotifyQuests>(*message); page && page->snapshot)
            {
                bytes += packet.bytes.size();
                rows += page->records.size();
                entries += page->history.size();
            }
            guest.Bind(ana).Receive(std::move(packet.bytes));
        }
        guest.UpdateAt(now);
        host.BetweenFrames();
        guest.BetweenFrames();
        hosts.Render();
        guests.Render();
    };
    for (uint32_t form = 1000; form < 2000; ++form)
    {
        home.records[form] = {form, kQuestComplete, 10, {10}};
        home.log.push_back({form, 10, 0});
    }
    home.records[lute] = {lute, 1, 15, {15}};
    home.records[radiant] = {radiant, 1, 5, {5}};
    home.log.push_back(firstItem);
    writer.onSave = [&] {
        away.records = home.records;
        away.log = home.log;
    };
    for (int i = 0; i < 4; ++i)
        frame();
    REQUIRE(host.Enter(ben, {CharacterId{802}, second}));
    for (int i = 0; i < 4; ++i)
        frame();
    REQUIRE(writer.saves == 1);
    REQUIRE(writer.key == guest.Entry().key);
    home.log.push_back(firstItem);
    host.JournalInput()->Notice(firstItem);
    home.records[radiant] = {radiant};
    host.JournalInput()->Changed(radiant);
    frame();
    host.Files({writer.key, writer.saved});
    for (int i = 0; i < 32; ++i)
        frame();
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(rows == 2);
    CHECK(entries == 2); // the repeat's two occurrences, none of the unrelated history
    CHECK(bytes < 256);
    CHECK(away.restores == 2);
    CHECK(away.notices.empty());
    CHECK(away.log == home.log);
    CHECK(away.records == home.records);
}

TEST_CASE_METHOD(JournalGames, "A late reader catches up silently while a live guest sees the selected items in order",
                 "[world][quests][req:party/the-partys:R1][req:general/arriving-later:R3][req:features/world:E4]")
{
    home.records[lute] = {lute, 1, 15, {15}, {{15, 1}}};
    home.log = {firstItem};
    away.log = home.log; // Already in the transferred save.
    away.privateFlags[lute] = 0x800;
    Frame();
    CHECK(away.records == home.records);
    CHECK(away.log == home.log);
    CHECK(away.notices.empty());
    CHECK(away.dialogue == std::vector{lute});
    const auto initial = away.restores;
    Frame(30);
    CHECK(home.reads[lute] == 1);
    CHECK(away.restores == initial);

    Join();
    home.records[lute] = {lute, 1, 20, {15, 20}, {{15, 3}, {20, 1}}};
    home.log.push_back(nextItem);
    host.JournalInput()->Notice(nextItem);
    host.JournalInput()->Notice(shown);
    host.JournalInput()->Changed(lute);
    Frame();
    CHECK(home.reads[lute] == 2);
    CHECK((away.notices == std::vector{nextItem, shown}));
    CHECK(away.log == home.log);
    CHECK(late.log == home.log);
    CHECK(late.notices.empty());
    CHECK(away.records == home.records);
    CHECK(late.records == home.records);
    CHECK(away.Flags(lute) == 0x801);
    CHECK(away.dialogue.size() == 1);

    // Repeated stage with identical final fields is still a real new entry.
    host.JournalInput()->Notice(nextItem);
    Frame();
    CHECK(away.notices.size() == 3);
    CHECK(late.notices == std::vector{nextItem});
    host.JournalInput()->Changed(lute);
    Frame();
    CHECK(away.notices.size() == 3);
    CHECK(away.restores == initial + 2);
}

TEST_CASE_METHOD(JournalGames, "A job's objective names its animal and counts in every journal, for a late guest too",
                 "[world][quests][text][req:party/the-partys:R1][req:general/same-on-every-game:R2]")
{
    // CR03 live: the pelt is a created item, so its role stays with the host while its name is shared.
    constexpr uint32_t bearPelt = 0x3ad52, killed = 0x25231, wanted = 0x25232;
    constexpr JournalNotice collect{radiant, 10, 1, true};
    QuestRecord job{radiant, 1, 10, {10}, {{10, 1}}, {{1, RoleKind::Reference, {0x1a697}}}};
    job.text = {3, {{4, bearPelt}}, {{killed, 0.f}, {wanted, 5.f}}};
    home.records[radiant] = {radiant, 0, 10, {10}}; // Stopped, and never started with words.
    host.JournalInput()->Changed(radiant);
    Frame();
    REQUIRE(away.records[radiant].stage == 10);
    CHECK(away.starts.empty());
    home.records[radiant] = job;
    host.JournalInput()->Notice(collect);
    host.JournalInput()->Changed(radiant);
    Frame();
    REQUIRE(away.notices == std::vector{collect});
    CHECK(away.said == std::vector{job.text}); // Already worded when the HUD shows it.
    CHECK(away.records[radiant].text == job.text);

    home.records[radiant].text.counts.front().value = 2.f;
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(away.records[radiant].text == home.records[radiant].text);
    CHECK(away.notices.size() == 1);

    // A created name means nothing here and is left out, without losing the rest.
    home.records[radiant].text.names.push_back({6, 0xff000843});
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(away.records[radiant].text.names == job.text.names);

    Join();
    Frame();
    CHECK(late.records[radiant].text == away.records[radiant].text);
    CHECK(late.said.empty());

    // The same job again is a new start. The old entry keeps its animal and its last count.
    const auto finished = away.records[radiant].text;
    home.records[radiant].text = {4, {{4, 0x3ad74}}, {{killed, 0.f}, {wanted, 5.f}}};
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(away.records[radiant].text == home.records[radiant].text);
    CHECK(late.records[radiant].text == home.records[radiant].text);
    for (auto* guestSide : {&away, &late})
    {
        // Same objective in the same state: without its own entry the list still names the first animal.
        CHECK(guestSide->listed[{radiant, 10, 3}] == 1);
        CHECK(guestSide->listed[{radiant, 10, 4}] == 1);
        CHECK(guestSide->starts[radiant].size() == 2);
        CHECK(guestSide->starts[radiant][3] == finished);
        CHECK(guestSide->starts[radiant][4] == home.records[radiant].text);
    }
    CHECK(finished.counts.front().value == 2.f);
}

TEST_CASE_METHOD(JournalGames, "A repeated job has its own journal entry whether a guest sees it start or catches up",
                 "[world][quests][text][join][req:party/the-partys:R1][req:general/arriving-later:R5]")
{
    constexpr uint32_t killed = 0x25231;
    constexpr JournalNotice collect{radiant, 10, 1, true};
    QuestRecord job{radiant, 1, 10, {10}, {{10, 1}}};
    job.text = {3, {{4, 0x3ad52}}, {{killed, 2.f}}};
    for (auto* port : {&home, &away, &late}) // The first job is in every save.
    {
        port->records[radiant] = job;
        port->starts[radiant][3] = job.text;
        port->listed[{radiant, 10, 3}] = 1;
    }
    Frame();
    REQUIRE(away.hud.empty());

    home.records[radiant].text = {4, {{4, 0x3ad74}}, {{killed, 0.f}}};
    host.JournalInput()->Notice(collect);
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(away.hud == std::vector{ObjectiveState{10, 1}}); // Shown once, not again by the state behind it.
    Join();
    Frame();
    CHECK(late.hud.empty()); // Someone who arrives later is not told of it.
    for (auto* guestSide : {&away, &late})
    {
        CHECK(guestSide->listed.size() == 2);
        CHECK(guestSide->listed[{radiant, 10, 3}] == 1);
        CHECK(guestSide->listed[{radiant, 10, 4}] == 1);
        CHECK(guestSide->starts[radiant][3] == job.text);
        CHECK(guestSide->starts[radiant][4] == home.records[radiant].text);
    }

    // A count on the same start neither lists nor shows it again.
    home.records[radiant].text.counts.front().value = 1.f;
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(away.hud.size() == 1);
    CHECK(late.hud.empty());
    CHECK(late.listed.size() == 2);
}

TEST_CASE_METHOD(JournalGames, "Completion, failure, stop and reset preserve the guest's screen choices",
                 "[world][quests][req:party/the-partys:R1][req:features/world:E4]")
{
    Frame();
    auto& row = home.records[lute];
    row = {lute, kQuestRunning | kQuestShown, 15, {15}, {{15, 1}}, {{5, RoleKind::Location, {0x18a56}}}};
    host.JournalInput()->Changed(lute);
    Frame();
    REQUIRE(away.records[lute].stage == row.stage);
    CHECK(away.records[lute].objectives == row.objectives);
    CHECK((guest.JournalInput()->Role(lute, 5) == RoleAddress{0, 0x18a56}));
    row.flags = kQuestComplete | kQuestShown;
    row.roles.clear();
    host.JournalInput()->Changed(lute);
    Frame();
    REQUIRE(away.status.size() == 1);
    CHECK(away.status.front().second == FinishNotice::Complete);
    CHECK(away.records[lute] == row);
    row = {lute};
    host.JournalInput()->Changed(lute);
    Frame();
    CHECK(away.records[lute] == row);
    row.flags = 0x42;
    host.JournalInput()->Changed(lute);
    Frame();
    REQUIRE(away.status.size() == 2);
    CHECK(away.status.back().second == FinishNotice::Fail);
    Join();
    Frame();
    CHECK(late.records[lute] == row);
    CHECK(late.status.empty());
}

TEST_CASE_METHOD(JournalGames, "One selected failed log entry issues no second completion and a personal quest stays local",
                 "[world][quests][req:party/the-partys:R1][req:general/once:R1]")
{
    REQUIRE_FALSE(guest.JournalInput()->Shared(localNeeds));
    home.records[localNeeds] = {localNeeds, 1};
    away.records[localNeeds] = {localNeeds};
    Frame();
    away.itemFails = true;
    home.records[lute] = {lute, 0x42, 20, {20}};
    host.JournalInput()->Notice(nextItem);
    host.JournalInput()->Notice({localNeeds, 10, 1});
    Frame();
    CHECK(away.notices == std::vector{nextItem});
    CHECK(away.records[lute] == home.records[lute]);
    CHECK(away.status.empty());
    CHECK(away.records.at(localNeeds).flags == 0);
}

TEST_CASE_METHOD(JournalGames, "Movement reaches the journal only while a shared role watches that form",
                 "[world][quests][actor-alias][req:party/the-partys:R1]")
{
    Frame();
    const auto input = host.JournalInput();
    constexpr uint32_t ref = 0x1a677;
    input->Moved(ref);
    CHECK(input->Drain().moved.empty());
    home.records[radiant] = {radiant, 1, 10, {10}, {}, {{4, RoleKind::Reference, {ref}}}};
    home.records[lute] = {lute, 1, 10, {10}, {}, {{6, RoleKind::Reference, {ref}}}};
    input->Changed(lute);
    input->Changed(radiant);
    Frame();
    for (uint32_t form = 1; form < 4000; ++form)
        input->Moved(form);
    input->Moved(ref);
    input->Moved(ref);
    CHECK(input->Drain().moved == std::set{ref});
    guest.JournalInput()->Moved(ref);
    CHECK(guest.JournalInput()->Drain().moved.empty());
    const auto luteReads = home.reads[lute];
    const auto radiantReads = home.reads[radiant];
    input->Moved(ref);
    input->Changed(lute);
    Frame();
    CHECK(home.reads[lute] == luteReads + 1);
    CHECK(home.reads[radiant] == radiantReads + 1);
    home.records[lute] = {lute};
    input->Changed(lute);
    Frame();
    input->Moved(ref);
    CHECK(input->Drain().moved == std::set{ref});
    input->Moved(ref);
    Frame();
    CHECK(home.reads[lute] == luteReads + 2); // One explicit clear, no longer watching ref.
    CHECK(home.reads[radiant] == radiantReads + 2);
    home.records[radiant] = {radiant};
    input->Changed(radiant);
    Frame();
    input->Moved(ref);
    CHECK(input->Drain().moved.empty());
}

TEST_CASE_METHOD(JournalGames, "Stopping a transferred quest hides the saved target without clearing its native alias",
                 "[world][quests][actor-alias][req:party/the-partys:R1][req:general/arriving-later:R3]")
{
    const QuestRole original{4, RoleKind::Reference, {0x1a677}};
    auto& row = home.records[radiant];
    row = {radiant, 1, 10, {10}, {{20, 1}}, {original}};
    away.records[radiant] = row;
    Frame();
    const auto input = guest.JournalInput();
    CHECK(input->Role(radiant, 4) == RoleAddress{0x1a677});
    row = {radiant};
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(input->Role(radiant, 4) == RoleAddress{});
    CHECK(away.records.at(radiant).roles == std::vector{original});
    CHECK(away.notices.empty());
    row = {radiant, 1, 10, {10}, {}, {{4, RoleKind::Reference, {0x1a678}}}};
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(input->Role(radiant, 4) == RoleAddress{0x1a678});
    input->Show(localNeeds, {{4, RoleAddress{0x1a678}}}, false);
    CHECK_FALSE(input->Role(localNeeds, 4));
    CHECK(away.records.at(radiant).roles == std::vector{original});
}

TEST_CASE_METHOD(JournalGames, "An NPC alias shows its target without adding its inventory a second time",
                 "[world][quests][actor-alias][req:party/the-partys:R1][req:general/once:R1]")
{
    constexpr HolderMenu merchant{0x1a67c, 93, true};
    const StackKey item{ItemId{0x39647}};
    hosts.population = std::vector<NpcObservation>{{merchant.form, 55, Dressed(guard)}};
    local.objects[merchant.form].handle = 55;
    remote.objects[merchant.form].handle = merchant.handle;
    Frame(12);
    // Skyrim filled the alias and added its item on the host. The holder stream arrives first.
    local.objects[merchant.form].items[item] = 1;
    guest.Holders().Use({merchant});
    Frame(12);
    REQUIRE(remote.objects.at(merchant.form).items.at(item) == 1);
    const auto writes = remote.writes;
    auto& row = home.records[radiant];
    row = {radiant, 1, 10, {10}, {{20, 1}}, {{3, RoleKind::Reference, {merchant.form}}}};
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(guest.JournalInput()->Role(radiant, 3) == RoleAddress{merchant.form});
    CHECK(away.records.at(radiant).roles.empty()); // The guest's actual alias was never filled.
    CHECK(remote.objects.at(merchant.form).items == local.objects.at(merchant.form).items);
    CHECK(remote.writes == writes);
    row.roles = {{3}};
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(guest.JournalInput()->Role(radiant, 3) == RoleAddress{});
    CHECK(remote.objects.at(merchant.form).items.at(item) == 1);
}

TEST_CASE_METHOD(JournalGames, "Loading a new quest target clears the last stale alias after the reader returns",
                 "[world][quests][alias-walks][req:features/world:E11][req:party/the-partys:R1]")
{
    Frame();
    constexpr uint32_t ref = 0x10a7c2;
    away.unloaded.insert(ref);
    auto& list = away.stale[ref];
    list.entries.remaining = 1;
    home.records[radiant] = {radiant, 1, 10, {10}, {}, {{3, RoleKind::Reference, {ref}, {}, 0x3c}}};
    host.JournalInput()->Changed(radiant);
    Frame();
    REQUIRE(guest.JournalInput()->Role(radiant, 3) == RoleAddress{ref});
    CHECK_FALSE(list.readAfterFree);
    CHECK(list.entries.remaining == 0);
    CHECK(list.freed);
}

TEST_CASE_METHOD(JournalGames, "Two markers release one remote promotion only after the last role clears",
                 "[world][quests][actor-alias][req:party/the-partys:R1]")
{
    Frame();
    constexpr uint32_t ref = 0x1a677;
    away.unloaded.insert(ref);
    auto& row = home.records[radiant];
    row = {radiant, 1, 10, {10}, {{20, 1}}, {{3, RoleKind::Reference, {ref}, {}, 0x3c},
                                          {4, RoleKind::Reference, {ref}, {}, 0x3c}}};
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(guest.JournalInput()->Role(radiant, 4) == RoleAddress{ref});
    row.roles[0] = {3};
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(away.released.empty());

    // A different quest can now find the persistent form without a second promotion.
    home.records[lute] = {lute, 1, 15, {15}, {}, {row.roles.back()}};
    host.JournalInput()->Changed(lute);
    Frame();
    row = {radiant};
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(away.released.empty());
    CHECK(guest.JournalInput()->Role(radiant, 4) == RoleAddress{});
    CHECK(guest.JournalInput()->Role(lute, 4) == RoleAddress{ref});
    home.records[lute] = {lute};
    host.JournalInput()->Changed(lute);
    Frame();
    CHECK((away.released == std::vector{std::pair{radiant, ref}}));
}

TEST_CASE_METHOD(JournalGames, "Reference and location roles replace, retry and clear independently of stage playback",
                 "[world][quests][actor-alias][req:party/the-partys:R1]")
{
    Frame();
    auto& row = home.records[radiant];
    row = {radiant, 1, 10, {10}, {}, {{3, RoleKind::Reference, {0x1a677}, {}, 0x3c, 2, -3},
                                     {5, RoleKind::Location, {0x18a56}}}};
    away.unavailable.insert(0x1a677);
    host.JournalInput()->Notice({radiant, 10, 1});
    Frame();
    REQUIRE(away.roles.size() == 1);
    CHECK(away.roles.front().form == 0x18a56);
    CHECK((guest.JournalInput()->Role(radiant, 5) == RoleAddress{0, 0x18a56}));
    CHECK(guest.JournalInput()->Role(radiant, 3) == RoleAddress{});
    away.unavailable.clear();
    Frame();
    CHECK(guest.JournalInput()->Role(radiant, 3) == RoleAddress{0x1a677});
    REQUIRE(away.roles.size() == 2);
    CHECK(away.roles.back().role == row.roles.front());
    CHECK(away.notices.size() == 1);
    row.roles.front().x = 4;
    host.JournalInput()->Moved(0x1a677);
    Frame();
    // A move refreshes the whole record, including the location in slot 5.
    const auto moved = std::find_if(away.roles.rbegin(), away.roles.rend(),
                                    [](const RoleTarget& target) { return target.role.slot == 3; });
    REQUIRE(moved != away.roles.rend());
    CHECK(moved->role == row.roles.front());
    CHECK(guest.JournalInput()->Role(radiant, 3) == RoleAddress{0x1a677});
    CHECK((guest.JournalInput()->Role(radiant, 5) == RoleAddress{0, 0x18a56}));
    row.roles = {{3}, {5, RoleKind::Location}};
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(guest.JournalInput()->Role(radiant, 3) == RoleAddress{});
    CHECK(guest.JournalInput()->Role(radiant, 5) == RoleAddress{});
    CHECK(away.records[radiant].roles.empty());
    CHECK(away.notices.size() == 1);
}

TEST_CASE_METHOD(JournalGames, "A quest item bound while both play reaches every bag, whoever picks it up",
                 "[world][quests][party-items][loose][req:features/items:E4][req:party/the-partys:R4]")
{
    const bool guestTakes = GENERATE(true, false);
    // Placed by the game's data, or created while the party plays and named by its drop.
    const bool created = GENERATE(false, true);
    CAPTURE(guestTakes, created);
    constexpr uint32_t form = 0x39656, slot = 11;
    constexpr ActionId drop{77};
    const SubjectId lying = created ? DropId(drop) : SubjectId{form};
    away.drops[drop] = form;
    const StackKey plain{ItemId{0x39647}};
    auto claw = plain;
    claw.alias = AliasId(lute, slot);
    claw.quest = true;
    for (auto* bag : {&a, &b})
    {
        bag->objects[lying] = true;
        bag->stacks[lying] = {plain, 1};
    }
    int binds{};
    away.onBind = [&](uint32_t quest, uint32_t at, uint32_t handle) {
        ++binds;
        CHECK(handle == form);
        b.stacks.at(lying).item.alias = AliasId(quest, at);
        b.stacks.at(lying).item.quest = true;
    };
    Frame();
    // 25052 fills the host's alias. Skyrim on a guest only displays it.
    a.stacks.at(lying).item = claw;
    home.records[lute] = {lute, kQuestRunning, 10, {10}, {}, {{slot, RoleKind::Reference, created ? ObjectId{0, drop} : ObjectId{form}}}};
    host.JournalInput()->Changed(lute);
    Frame();
    REQUIRE((guestTakes ? guest : host).Items().PickUp(lying));
    Frame();
    CHECK(binds == 1);
    for (auto* bag : {&a, &b})
    {
        CHECK(bag->CountStack(claw) == 1);
        CHECK(bag->CountStack(plain) == 0);
        CHECK_FALSE(bag->objects.at(lying));
    }
}

TEST_CASE("An item the console placed, then bound to a quest, leaves both floors when either player takes it",
          "[world][quests][party-items][loose][req:features/items:E4][req:party/the-partys:R4]")
{
    // The host publishes the placement as a plain drop. The quest binds its own item afterwards.
    const bool guestTakes = GENERATE(true, false);
    CAPTURE(guestTakes);
    constexpr uint32_t base = 0x39647, slot = 11;
    FakeInventory a, b;
    FakeWorld here, there;
    FakeCopies hosts, guests;
    FakeQuests home, away;
    FixtureGame host{world, ana, ana, first, {.inventory = a, .copies = &hosts, .objects = &here, .quests = &home}};
    Game guest{world, ben, ana, second, {.inventory = b, .copies = &guests, .objects = &there, .quests = &away}};
    uint64_t now{1000};
    const auto frames = [&](int aCount) {
        for (int i = 0; i < aCount; ++i)
        {
            now += 50;
            for (auto& packet : guest.Outgoing())
                host.Bind(ben).Receive(std::move(packet.bytes));
            host.UpdateAt(now);
            for (auto& packet : host.Outgoing())
                guest.Bind(ana).Receive(std::move(packet.bytes));
            guest.UpdateAt(now);
            host.BetweenFrames();
            guest.BetweenFrames();
        }
    };
    REQUIRE(host.Join(ana, {first}));
    REQUIRE(host.Join(ben, {second}));
    guests.player = Dressed(second);
    for (auto* port : {&home, &away})
        port->records[lute] = {lute};
    here.sites[first.actor] = DropSite{0x13487, 0, {90, 55, 20}};
    here.items.insert(base);
    frames(8);
    const auto place = ConsoleEdit("PlaceAtMe", "player.placeatme 39647 1", 0x14);
    REQUIRE(place);
    REQUIRE(host.Objects().Inputs()->Console(*place, false));
    frames(12);
    REQUIRE(a.twins.size() == 1);
    const auto id = a.twins.begin()->first;
    REQUIRE(SessionDrop(id));
    REQUIRE(b.twins.contains(id));

    const StackKey plain{ItemId{base}};
    auto claw = plain;
    claw.alias = AliasId(lute, slot);
    claw.quest = true;
    away.drops[DropAction(id)] = b.twins.at(id).form;
    away.onBind = [&](uint32_t, uint32_t, uint32_t) { b.stacks.at(id).item = claw; };
    a.stacks.at(id).item = claw;
    home.records[lute] = {lute, kQuestRunning, 10, {10}, {}, {{slot, RoleKind::Reference, ObjectId{0, DropAction(id)}}}};
    host.JournalInput()->Changed(lute);
    frames(8);
    REQUIRE(b.stacks.at(id).item == claw);
    REQUIRE((guestTakes ? guest : host).Items().PickUp(id));
    frames(8);
    for (auto* bag : {&a, &b})
    {
        CHECK(bag->CountStack(claw) == 1);
        CHECK(bag->CountStack(plain) == 0);
        CHECK_FALSE(bag->objects.at(id));
    }
}

TEST_CASE_METHOD(JournalGames, "A generated actor's role waits for the same live copy and forgets a superseded retry",
                 "[world][quests][actor-alias][req:party/the-partys:R1]")
{
    Frame();
    constexpr uint32_t actor = 0xff002134;
    auto& row = home.records[radiant];
    row = {radiant, 1, 10, {10}, {}, {{3, RoleKind::Reference, {actor}}}};
    host.JournalInput()->Notice({radiant, 10, 2});
    Frame();
    CHECK(away.roles.empty());
    guests.refuse = BuildStep::Create;
    hosts.population = std::vector<NpcObservation>{{actor, 17, Dressed({})}};
    Frame(25);
    CHECK(away.roles.empty());
    const auto id = NpcSubject(actor);
    const auto pending = guest.Actors().Status();
    REQUIRE(pending->actors.contains(id));
    const auto life = pending->actors.at(id).record.actor.body;
    CHECK_FALSE(pending->actors.at(id).binding);
    CHECK_FALSE(guests.actors.contains(id));

    // AfterBuild sleeps after a refused Create. A new report for the same life wakes it.
    guests.refuse.reset();
    guests.hasProcess = false;
    ++hosts.population->front().actor->state.level;
    Frame(10);
    REQUIRE(guests.actors.contains(id));
    auto& native = guests.actors.at(id);
    REQUIRE(native.key.body == life);
    REQUIRE(guest.Actors().Status()->actors.at(id).binding == native.key);
    REQUIRE_FALSE(guest.Actors().Status()->actors.at(id).ready);
    CHECK(away.roles.empty());

    // The registration becomes usable without another change to the quest.
    native.process = true;
    guest.Actors().Changed({native.key, native.key});
    Frame(10);
    REQUIRE(guest.Actors().Status()->actors.at(id).ready);
    REQUIRE(away.roles.size() == 1);
    const auto& target = away.roles.front();
    REQUIRE(target.copy);
    CHECK(target.copy->form != actor);
    CHECK(target.copy->body == life);
    CHECK(guest.JournalInput()->Role(radiant, 3) == RoleAddress{target.copy->form});
    CHECK(target.copy->body == target.role.actor);
    CHECK(away.notices.size() == 1);
    row.roles = {{3}};
    host.JournalInput()->Changed(radiant);
    Frame(20);
    CHECK(guest.JournalInput()->Role(radiant, 3) == RoleAddress{});
    CHECK(away.notices.size() == 1);
}

TEST_CASE_METHOD(JournalGames, "Clearing a waiting role wins over a late copy becoming ready",
                 "[world][quests][actor-alias][req:party/the-partys:R1]")
{
    Frame();
    constexpr uint32_t actor = 0xff002145;
    const auto id = NpcSubject(actor);
    guests.hasProcess = false;
    hosts.population = std::vector<NpcObservation>{{actor, 27, Dressed({})}};
    Frame(12);
    REQUIRE(guests.actors.contains(id));
    auto& row = home.records[radiant];
    row = {radiant, 1, 10, {10}, {}, {{3, RoleKind::Reference, {actor}}}};
    host.JournalInput()->Notice({radiant, 10, 3});
    Frame();
    REQUIRE_FALSE(guest.Actors().Status()->actors.at(id).ready);
    CHECK(away.roles.empty());

    row.roles = {{3}};
    host.JournalInput()->Changed(radiant);
    auto& native = guests.actors.at(id);
    native.process = true;
    guest.Actors().Changed({native.key, native.key});
    Frame(16);
    REQUIRE(guest.Actors().Status()->actors.at(id).ready);
    REQUIRE(away.roles.size() == 1);
    CHECK_FALSE(away.roles.front().copy);
    CHECK(guest.JournalInput()->Role(radiant, 3) == RoleAddress{});
    CHECK(away.notices.size() == 1);
}

TEST_CASE_METHOD(JournalGames, "A guest arriving before the host copy has a process is judged once after readiness",
                 "[world][quests][story][req:party/who-the-player-is:R1]")
{
    hosts.hasProcess = false;
    guest.JournalInput()->deeds.Post({second, enters});
    Frame(12);
    REQUIRE(hosts.actors.contains(second.actor));
    REQUIRE_FALSE(host.Actors().Status()->actors.at(second.actor).ready);
    CHECK(home.raised.empty());
    auto& player = hosts.actors.at(second.actor);
    player.process = true;
    host.Actors().Changed({player.key, player.key});
    Frame(16);
    REQUIRE(home.raised.size() == 1);
    CHECK(home.raised.front().second == player.key);
}

TEST_CASE_METHOD(JournalGames, "A guest's own arrival reaches one host story tree with the correct character",
                 "[world][story][arrivals][req:party/who-the-player-is:R1][req:features/world:E5]"
                 "[req:general/same-on-every-game:R5]")
{
    Join();
    Frame();
    const auto owner = guest.JournalInput();
    const auto judge = host.JournalInput();
    owner->deeds.Post({second, enters});
    CHECK(away.inspected == 0);
    Frame();
    REQUIRE(home.raised.size() == 1);
    const auto& [event, copy] = home.raised.front();
    CHECK(event.player == second);
    CHECK(copy.body == second);
    CHECK(event.type == arrival);
    CHECK((event.members == std::vector<StoryMember>{{StoryKind::Player}, {StoryKind::Form, 0x18a55},
                                                     {StoryKind::Form, 0x18a56}}));
    REQUIRE(hosts.actors.contains(second.actor));
    CHECK(hosts.actors.at(second.actor).key == copy);
    CHECK(away.raised.empty());
    CHECK(late.raised.empty());
    const auto view = host.ScriptInput()->View();
    const StoryVisit arrivalVisit{1, StorySource::Arrival, copy.form, 0x18a56};
    const StoryVisit localVisit{1, StorySource::Arrival, away.PlayerHandle(), 0x18a56};
    CHECK_FALSE(owner->Begin(localVisit, *guest.ScriptInput()->View()).process);
    CHECK_FALSE(owner->Begin(arrivalVisit, *guest.ScriptInput()->View()).process);
    const auto choice = judge->Begin(arrivalVisit, *view);
    REQUIRE(choice.process);
    REQUIRE(choice.cause);
    CHECK(choice.cause->line.player == ben);
    CHECK(choice.cause->line.character == second);
    CHECK(judge->Begin(arrivalVisit, *view).process); // Skyrim timed out on its first pass.
    judge->Done(1);
    // Skyrim makes the draw. Vary the quest observed on the host.
    const auto selected = GENERATE(radiant, lute);
    home.records[selected] = {selected, 1, 5, {5}};
    judge->Changed(selected);
    CHECK_FALSE(judge->Begin({2, StorySource::Arrival, 114, 0x18a56}, *view).process);
    CHECK_FALSE(judge->Begin({3, StorySource::Arrival, copy.form, 0x18a55}, *view).process);
    const auto kill = judge->Begin({4, StorySource::Kill, copy.form}, *view);
    REQUIRE(kill.cause);
    CHECK(kill.cause->line.player == ben);
    Frame();
    CHECK(home.records.at(selected).stage == 5);
    CHECK(away.records == home.records);
    CHECK(late.records == home.records);
}

TEST_CASE_METHOD(JournalGames, "A departing guest leaves the location open for the next story arrival",
                 "[story][arrivals][req:party/who-the-player-is:R1][req:features/world:E5]")
{
    Frame();
    guest.JournalInput()->deeds.Post({second, enters});
    Frame();
    REQUIRE(home.raised.size() == 1);
    const auto judge = host.JournalInput();
    const auto copy = home.raised.front().second;
    REQUIRE(judge->Begin({1, StorySource::Arrival, copy.form, 0x18a56}, *host.ScriptInput()->View()).process);
    judge->Done(1);

    host.Leave(ben);
    Frame();
    const StoryVisit next{2, StorySource::Arrival, home.PlayerHandle(), 0x18a56};
    CHECK(judge->Begin(next, *host.ScriptInput()->View()).process);
    judge->Done(next.id);
}

TEST_CASE_METHOD(JournalGames, "A late deed cannot use a replacement or fall back to the host's player",
                 "[world][story][req:party/who-the-player-is:R1][req:party/who-the-player-is:R2]")
{
    Frame();
    const auto input = guest.JournalInput();
    input->deeds.Post({first, enters});
    input->deeds.Post({second, {{10, StorySource::Ordinary, {StoryField::Integer}}, {12}}});
    away.handles[8] = {0xfee1, true};
    input->deeds.Post({second, enters});
    Frame();
    CHECK(home.raised.empty());
    away.handles[8] = {0x14, true};
    input->deeds.Post({second, enters});
    Frame();
    REQUIRE(home.raised.size() == 1);
    auto view = *host.ScriptInput()->View();
    std::erase_if(view.party, [](const auto& member) { return member.player == ben; });
    CHECK_FALSE(host.JournalInput()->Begin({1, StorySource::Arrival}, view).process);
    host.JournalInput()->Done(1);
}

TEST_CASE_METHOD(JournalGames, "A native host arrival wins before the following guest reaches the same door",
                 "[story][arrivals][req:party/who-the-player-is:R1][req:features/world:E5]")
{
    Frame();
    const auto judge = host.JournalInput();
    const auto view = host.ScriptInput()->View();
    const StoryVisit firstIn{70, StorySource::Arrival, home.PlayerHandle(), 0x18a56};
    REQUIRE(judge->Begin(firstIn, *view).process);
    judge->Done(firstIn.id);
    Frame();
    CHECK(home.raised.empty());

    guest.JournalInput()->deeds.Post({second, enters});
    Frame(12);
    REQUIRE(home.raised.size() == 1);
    const auto& [event, copy] = home.raised.front();
    CHECK(copy.body == second);
    REQUIRE(event.members.size() == 3);
    CHECK((event.members.back() == StoryMember{StoryKind::Form, 0x18a56}));
    CHECK_FALSE(judge->Begin({1, StorySource::Arrival, copy.form, 0x18a56}, *view).process);
    judge->Done(1);
    CHECK(away.raised.empty());
}

TEST_CASE_METHOD(JournalGames, "A skill increase reaches the host with its owner while a copied kill stays local",
                 "[story][skills][req:party/who-the-player-is:R1][req:party/who-the-player-is:E5]")
{
    constexpr uint32_t skill = 0x534b494c, kill = 0x4b494c4c;
    home.schemas[skill] = {skill, StorySource::Ordinary, {StoryField::Integer}};
    home.schemas[kill] = {kill, StorySource::Kill, {StoryField::Handle, StoryField::Handle}};
    home.schemas[11] = {11, StorySource::Ordinary, {StoryField::Handle}};
    Frame();
    const auto input = guest.JournalInput();
    input->deeds.Post({second, {home.schemas.at(skill), {17}}});
    away.handles[9] = {0x1a67c, true};
    input->deeds.Post({second, {home.schemas.at(kill), {9, 8}}});
    input->deeds.Post({second, {home.schemas.at(11), {9}}});
    Frame(12);
    REQUIRE(home.raised.size() == 1);
    const auto& [event, copy] = home.raised.front();
    CHECK(event.type == skill);
    CHECK((event.members == std::vector<StoryMember>{{StoryKind::Number, 17}}));
    CHECK(event.player == second);
    CHECK(copy.body == second);
    const auto choice = host.JournalInput()->Begin({1, StorySource::Ordinary}, *host.ScriptInput()->View());
    REQUIRE(choice.process);
    REQUIRE(choice.cause);
    CHECK(choice.cause->line.player == ben);
    host.JournalInput()->Done(1);
    CHECK(away.raised.empty());
}

TEST_CASE_METHOD(JournalGames, "Only a placed quest target kept by the guest follows a departure off screen",
                 "[copies][quests][placed-identity][req:party/the-partys:R1][req:features/actors:E6]")
{
    constexpr uint32_t ref = 0x1a699;
    const SubjectId id{ref};
    const Location distantCell{GeneratedCell(0x3c, 11, -1), 48000, -110, 70};
    home.records[radiant] = {radiant, 1, 10, {10}, {{20, 1}}, {{3, RoleKind::Reference, {ref}, {}, 0x3c}}};
    hosts.population = std::vector<NpcObservation>{{ref, 22, Dressed({})}};
    hosts.aliases.insert(ref);
    enum class Owner : uint8_t { None, Plugin, Quest };
    const auto owner = GENERATE(Owner::None, Owner::Plugin, Owner::Quest);
    const bool held = owner != Owner::None;
    if (held)
        guests.persistent.insert(ref);
    Frame(16);
    REQUIRE(guests.actors.contains(id));
    REQUIRE_FALSE(away.roles.empty());
    const auto target = away.roles.back().form;
    REQUIRE(target == guests.actors.at(id).key.form);
    hosts.departures[22] = {false, distantCell};
    hosts.population->clear();
    Frame();
    CHECK_FALSE(guests.actors.contains(id));
    CHECK(guests.hidden.contains(target));
    CHECK_FALSE(guests.deleted.contains(id));
    CHECK(guests.questTargets.contains(target) == held);
    if (held)
        CHECK(guests.questTargets.at(target) == distantCell);
    CHECK(away.roles.back().form == target);
    if (owner == Owner::Quest)
    {
        home.records[radiant].roles.clear();
        host.JournalInput()->Changed(radiant);
        Frame();
        CHECK(away.records[radiant].roles.empty());
        // Skyrim releases the last alias owner in a detached cell. The reference can vanish.
        guests.persistent.erase(target);
        guests.unavailable.insert(target);
        Frame();
        CHECK_FALSE(guests.persistent.contains(target));
        CHECK_FALSE(guests.actors.contains(id));
        CHECK_FALSE(guests.StartModel(target));
    }
    REQUIRE(guest.ReleaseWorld());
    CHECK(guests.persistent.contains(target) == (owner == Owner::Plugin));
    CHECK_FALSE(guests.deleted.contains(id));
}

TEST_CASE_METHOD(JournalGames, "A frame of quest writes arrives whole and a single alias can clear on its own",
                 "[world][quests][alias-clear][req:party/the-partys:R1][req:features/world:E6]")
{
    Frame();
    const auto reads = home.reads[radiant];
    const auto restores = away.restores;
    auto& row = home.records[radiant];
    row = {radiant, 1, 20, {10, 20}};
    host.JournalInput()->Changed(radiant);
    row.objectives = {{20, 1}};
    host.JournalInput()->Changed(radiant);
    row.roles = {{3, RoleKind::Reference, {0x1a677}, {}, 0x3c, 2, -3},
                 {4, RoleKind::Reference, {0x1a678}, {}, 0x18ee2},
                 {5, RoleKind::Location, {0x18a56}},
                 {6, RoleKind::Location, {0x18a57}}};
    host.JournalInput()->Changed(radiant);
    Frame(1);
    REQUIRE(home.reads[radiant] == reads + 1);
    Frame();
    CHECK(away.restores == restores + 1);
    auto journal = row;
    journal.roles.clear(); // The guest resolves roles separately against local references.
    REQUIRE(away.records.at(radiant) == journal);
    REQUIRE(away.roles.size() == 4);
    CHECK(away.roles.front().role == row.roles.front());
    const auto input = guest.JournalInput();
    CHECK(input->Role(radiant, 3) == RoleAddress{0x1a677});
    CHECK((input->Role(radiant, 5) == RoleAddress{0, 0x18a56}));

    const bool location = GENERATE(false, true);
    if (location)
        row.roles[2] = {5, RoleKind::Location};
    else
        row.roles[0] = {3};
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(home.reads[radiant] == reads + 2);
    CHECK(away.records.at(radiant) == journal);
    CHECK(input->Role(radiant, 3) == (location ? RoleAddress{0x1a677} : RoleAddress{}));
    CHECK(input->Role(radiant, 4) == RoleAddress{0x1a678});
    CHECK(input->Role(radiant, 5) == (location ? RoleAddress{} : RoleAddress{0, 0x18a56}));
    CHECK((input->Role(radiant, 6) == RoleAddress{0, 0x18a57}));
    CHECK(away.notices.empty());

    row.flags = 0x42;
    row.roles.clear();
    row.objectives.clear();
    host.JournalInput()->Changed(radiant);
    Frame();
    CHECK(away.records.at(radiant) == row);
    for (const uint32_t slot : {3u, 4u, 5u, 6u})
        CHECK(input->Role(radiant, slot) == RoleAddress{});
}

TEST_CASE_METHOD(JournalGames, "A console stage on the guest's own werewolf quest leaves the host quest stopped",
                 "[world][console][system-quests][req:features/tools:R6]")
{
    constexpr uint32_t beast = 0x2ba16;
    home.records[beast] = {beast};
    away.records[beast] = {beast, kQuestRunning};
    const auto input = guest.JournalInput();
    Frame();
    REQUIRE_FALSE(ConsoleEdit("SetStage", "setstage 2BA16 100", 0));
    REQUIRE(DecideStage(false, input->Shared(beast), false) == StageAction::Vanilla);
    away.records[beast] = {beast, kQuestRunning, 100, {100}};
    input->Changed(beast);
    Frame(30);
    CHECK(away.records.at(beast).stage == 100);
    CHECK(home.records.at(beast) == QuestRecord{beast});
    CHECK(home.notices.empty());
}

TEST_CASE_METHOD(TransportGames, "Journal roles change between frames and disconnect discards a delivered change",
                 "[quests][transport][engine-scheduling][req:party/the-partys:R1]")
{
    auto& source = local.journal.records[radiant];
    auto& target = visitor.journal;
    source = {radiant};
    target.records[radiant] = source;
    Connect();
    const auto input = guest.Playing()->JournalInput();
    constexpr uint32_t ref = 0x1a677;
    const auto deliver = [&] {
        bool received = false;
        guest.ObservePackets([&](const PacketView& packet) {
            if (!packet.incoming)
                return;
            Wire::Buffer::Reader in(packet.bytes);
            WorldId stamp{};
            Wire::Read(in, stamp);
            const auto message = NotifyMessageFactory{}.Extract(in);
            REQUIRE(message);
            if (const auto* page = MessageAs<NotifyQuests>(*message); page && !page->snapshot)
                for (const auto& record : page->records)
                    if (record.form == radiant)
                        received = true;
        });
        host.Playing()->JournalInput()->Changed(radiant);
        for (int i = 0; i < 100 && !received; ++i)
        {
            local.Frame(++now);
            guest.Update(now);
        }
        guest.ObservePackets({});
        REQUIRE(received);
    };
    const QuestRecord started{radiant, 1, 10, {10}, {}, {{4, RoleKind::Reference, {ref}}}};
    source = started;
    REQUIRE_FALSE(input->Role(radiant, 4));
    deliver();
    CHECK_FALSE(input->Role(radiant, 4));
    CHECK(target.roles.empty());
    guest.BetweenFrames();
    CHECK(input->Role(radiant, 4) == RoleAddress{ref});

    source = {radiant};
    deliver();
    CHECK(input->Role(radiant, 4) == RoleAddress{ref});
    guest.BetweenFrames();
    CHECK(input->Role(radiant, 4) == RoleAddress{});

    source = started;
    const auto restores = target.restores;
    const auto opened = target.opened;
    deliver();
    guest.Close();
    guest.BetweenFrames();
    REQUIRE_FALSE(guest.Playing());
    CHECK(target.restores == restores);
    CHECK(target.opened == opened);
    CHECK(input->Role(radiant, 4) == RoleAddress{});
}

TEST_CASE_METHOD(JournalGames, "The Stables role and a native alias fill keep the bought horse pickable",
                 "[names][mounts][actor-alias][req:features/actors:E3]")
{
    constexpr uint32_t stables = 0x68d73, horse = 0xff001234, otherHorse = 0xff001235, base = 0x109e3d;
    const bool otherMessage = GENERATE(false, true);
    const uint32_t flags = otherMessage ? 0x100 : 0x4102;
    const uint32_t named = otherMessage ? 7 : 40;
    home.records[stables] = {stables};
    away.records[stables] = {stables};
    auto animal = Dressed({});
    animal.looks.base = base;
    animal.looks.name = "Horse";
    guests.bases[base] = {animal.looks};
    hosts.population = std::vector<NpcObservation>{{otherHorse, 56, animal}};
    animal.looks.name = "Prisoner's Horse";
    hosts.population->push_back({horse, 55, animal});
    Frame(14);
    auto& copy = guests.actors.at(NpcSubject(horse));
    REQUIRE(copy.looks.name == animal.looks.name);
    REQUIRE(guests.customNames.contains(copy.key.registration));

    auto& row = home.records.at(stables);
    row = {stables, 1, 10, {10}, {}, {{40, RoleKind::Reference, {horse}}}};
    if (otherMessage)
        row.roles.push_back({7, RoleKind::Reference, {horse}});
    host.JournalInput()->Changed(stables);
    Frame();
    REQUIRE(guest.JournalInput()->Role(stables, 40) == RoleAddress{copy.key.form});
    REQUIRE(guest.JournalInput()->Role(stables, named) == RoleAddress{copy.key.form});
    CHECK(away.records.at(stables).roles.empty()); // A replicated role never runs 25052.
    CHECK(copy.looks.name == animal.looks.name);

    // A local stores-text fill can still run 25111 on any named alias in the quest.
    // Check immediately, before the next copy update could mask an empty crosshair name.
    if (flags & 0x100)
        for (const auto& alias : row.roles)
            if ((alias.slot == 40 && (flags & 0x4000)) || alias.slot == named)
                guests.ClearCachedName(copy);
    CHECK(copy.looks.name == "Prisoner's Horse");
    CHECK(guests.bases.at(base).looks.name == "Horse");

    // Neither an unrelated reference with identical text nor a later native rename belongs to us.
    auto& other = guests.actors.at(NpcSubject(otherHorse));
    REQUIRE_FALSE(guests.customNames.contains(other.key.registration));
    other.looks.name = copy.looks.name;
    guests.ClearCachedName(other);
    CHECK(other.looks.name.empty());
    copy.looks.name = "Local rename";
    guests.ClearCachedName(copy);
    CHECK(copy.looks.name.empty());
}
