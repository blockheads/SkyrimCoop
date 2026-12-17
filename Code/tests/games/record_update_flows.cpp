#include <Messages/CharacterSheetMessages.h>
#include <algorithm>
#include <bit>
#include <fake/CharacterDirectory.h>
#include <fake/FakeTime.h>
#include <fake/FixtureGame.h>
#include <fake/SaveGames.h>
#include <fake/ShopGames.h>
#include <fake/TransportGames.h>
#include <fstream>
#include <join/Images.h>
#include <join/PartyArchive.h>
#include <join/SavePublication.h>
#include <join/rules/Progress.h>
#include <string_view>
#include <utility>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
CharacterSheet PlayerSheet(const char* apName)
{
    CharacterSheet sheet;
    sheet.name = apName;
    sheet.base = "player base";
    for (uint8_t id = 6; id <= 23; ++id)
        sheet.values[id] = 50;
    sheet.permanent = {{24, 100}, {25, 110}, {26, 120}, {32, 300}};
    sheet.values.insert(sheet.permanent.begin(), sheet.permanent.end());
    sheet.values[133] = 2;
    return sheet;
}
} // namespace

TEST_CASE("An already loaded host opens the saved story without replaying rewards or replacing equipment",
          "[records][rewards][join][req:features/session:R2]")
{
    FakeInventory bag;
    Game host(world, ana, ana, first, {.inventory = bag});
    StackKey worn{boots};
    worn.worn = true;
    Character local{hostId, first, {{worn, 1}, {goldStack, 18}}, {}, 999, true, 101, PlayerSheet("Ana")};
    bag.bag = local.bag;
    WorldSave saved;
    saved.key = {rewindWorld, ActionId{1}};
    saved.story = StoryId{27};
    saved.rewards = {{token, 3}};
    const Character other{CharacterId{803}, third, {}, saved.story, 1, true, 101, PlayerSheet("Ria")};
    const Character friendRecord{guestId, second, {}, saved.story, 0, true, 202, PlayerSheet("Ben")};
    saved.characters = {{hostId, first, {}, saved.story, 1, true, 101, PlayerSheet("Old")}, other, friendRecord};

    REQUIRE(host.OpenHost(local, &saved));
    CHECK(host.World() == world);
    local.lastWorld = saved.story;
    local.receivedThrough = 1;
    CHECK(host.PlayingCharacter(ana) == local);
    CHECK(host.SavedCharacters(101) == std::vector<Character>{other});
    CHECK(host.SavedCharacters(202) == std::vector<Character>{friendRecord});
    CHECK_FALSE(host.PlayingCharacter(ben));
    const auto selected = host.Preview(friendRecord);
    REQUIRE(selected);
    CHECK(selected->bag.at(StackKey{token}) == 3);
    CHECK(selected->receivedThrough == 1);

    // A script spends gold before the first frame. No install should put it back.
    --bag.bag.at(goldStack);
    host.UpdateAt(0);
    host.BetweenFrames();
    CHECK(bag.adjustments == 0);
    CHECK(bag.bag.at(goldStack) == 17);
    CHECK(bag.bag.at(worn) == 1);
}

TEST_CASE("Host sheet reports go through the same inbox and cannot open or claim a different character",
          "[records][join][req:features/session:R2]")
{
    FakeInventory bag;
    Game host(world, ana, ana, first, {.inventory = bag});
    Character local{hostId, first, {}, {}, 0, true, 101, PlayerSheet("Ana")};
    WorldSave collision;
    collision.key = {rewindWorld, ActionId{1}};
    collision.story = StoryId{42};
    collision.characters = {local};
    collision.characters.front().account = 202;
    auto anonymous = local;
    anonymous.id = {};
    CHECK_FALSE(host.OpenHost(anonymous, nullptr));
    CHECK_FALSE(host.OpenHost(local, &collision));
    CHECK_FALSE(host.PlayingCharacter(ana));
    REQUIRE(host.OpenHost(local, nullptr));
    local.lastWorld = static_cast<StoryId>(world);
    auto oversized = PlayerSheet("Too long");
    oversized.name.resize(65537, 'x'); // A 16-bit wire length would turn this into a valid one-letter name.
    host.ReportCharacter(hostId, first, std::move(oversized));
    host.UpdateAt(0);
    CHECK(host.PlayingCharacter(ana) == local);

    auto changed = *local.sheet;
    changed.level = 12;
    host.ReportCharacter(hostId, first, changed);
    CHECK(host.PlayingCharacter(ana) == local);
    host.UpdateAt(0);
    local.sheet = changed;
    CHECK(host.PlayingCharacter(ana) == local);
    CHECK_FALSE(host.OpenHost(local, nullptr));
}

TEST_CASE_METHOD(SaveGames, "A guest's current sheet reaches the next save and the private roster on leave",
                 "[records][join][save][req:features/session:R2]")
{
    brought.account = 202;
    brought.sheet = PlayerSheet("Ben");
    StackKey sword{ItemId{0x12eb7}};
    sword.health = 1.1f;
    brought.bag[sword] = 1;
    Arrive();
    CHECK_FALSE(guest.PlayingCharacter(ana));
    CHECK_FALSE(guest.PlayingCharacter(ben));
    auto changed = *brought.sheet;
    changed.skills[4] = {57, 12.5f, 50, 1};
    changed.perks[23] = 1;
    changed.ingredients = {{0x77e1c, {5, 2}}, {0xfe005801, {15, 3}}};
    changed.enchantments = {0x10fb95, 0x02000abc};
    auto& personal = changed.personal;
    personal.favorites = {{sword, 2}, {StackKey{boots}, -1}};
    personal.training = 3;
    personal.firstPerson = true;
    personal.damage = {-40.f, -12.5f, 0.f};
    personal.effects = {{55, 0, 9, 20}, {0x5ad5c, 3, 2.5f, 60}};
    personal.cooldowns[0xe40c8] = 1300;
    guest.ReportCharacter(guestId, second, changed);
    REQUIRE(host.Grant({token, 2}));
    auto expected = host.PlayingCharacter(ben);
    REQUIRE(expected);
    REQUIRE(expected->sheet == brought.sheet);
    expected->sheet = changed;
    Frame();
    CHECK(host.PlayingCharacter(ben) == expected);
    const auto records = ReadRecords(SaveNow());
    REQUIRE(records);
    CHECK(std::ranges::count(records->characters, *expected) == 1);

    guest.ReportCharacter(guestId, second, PlayerSheet("Late"));
    for (auto& packet : guest.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    host.Leave(ben);
    host.UpdateAt(now);
    CHECK_FALSE(host.PlayingCharacter(ben));
    CHECK(host.SavedCharacters(202) == std::vector<Character>{*expected});

    // The host keeps playing. Neither the short effect nor the cooldown runs down while Ben is away.
    host.UpdateAt(now + 5000000);
    host.BetweenFrames();
    const auto offline = host.SavingRecords();
    REQUIRE(offline);
    const auto later = ReadRecords(*offline);
    REQUIRE(later);
    CHECK(std::ranges::count(later->characters, *expected) == 1);
}

TEST_CASE("A joined guest's timed effects and cooldowns age until a save, and stop when it leaves",
          "[records][own-state][save][req:features/session:R2][req:party/each-players-own:R6]")
{
    FakeTime clock;
    SaveGames games{{.time = &clock}};
    games.brought.account = 202;
    auto& sheet = games.brought.sheet.emplace(PlayerSheet("Ben"));
    auto& personal = sheet.personal;
    personal.effects = {{0xfb99a, 0, 100, 1440}, {0xfb99a, 1, 100, 130}};
    personal.cooldowns = {{0xe40c8, 50}, {0xe40c9, 500}};
    auto& quest = personal.scripts[41];
    quest.clocksKnown = true;
    quest.real = {500, true};
    quest.game = {600, false};
    quest.fields = {{"needs", "age", FieldKind::ElapsedDays, std::bit_cast<uint32_t>(0.5f)}};
    clock.local.processSeconds = 1000;
    games.Arrive();

    PartyArchive archive;
    SavePublication access;
    const auto publish = [&] {
        const auto boundary = access.Begin(SaveMode::Host, static_cast<uint64_t>(world));
        const auto records = archive.Publish(games.host);
        REQUIRE(access.Publish(boundary, records, archive.TakeSamples()));
        return access.Read();
    };
    const auto timers = [&](const std::optional<WorldSave>& save) {
        REQUIRE(save);
        const auto row = std::ranges::find(save->characters, guestId, &Character::id);
        REQUIRE(row != save->characters.end());
        REQUIRE(row->sheet);
        CHECK(row->sheet->personal.scripts == personal.scripts);
        return row->sheet->personal;
    };
    const auto read = [&](const SavePublication::View& view) {
        const auto bytes = WriteParty(*view);
        REQUIRE(bytes);
        return timers(ReadRecords(*bytes));
    };
    const auto initial = publish();
    games.now += 30000; // The process clock is still paused, even if the calendar changes.
    clock.local.calendar->Time = 12;
    games.Frame();
    CHECK(read(publish()) == personal);

    clock.local.processSeconds = 1060;
    games.Frame();
    const auto pinned = publish();
    CHECK(pinned->records == initial->records);
    const auto saved = read(pinned);
    CHECK(saved.effects == std::vector<TimedEffect>{{0xfb99a, 0, 160, 1440}});
    CHECK(saved.cooldowns == std::map<uint32_t, float>{{0xe40c9, 440}});
    const auto files = games.SaveNow();
    CHECK(timers(ReadRecords(files)) == saved);

    SECTION("A private capture for the next arrival ages the same reported sheet once")
    {
        const auto before = games.writer.saves;
        REQUIRE(games.host.Enter(cy, {CharacterId{803}, third}));
        games.host.BetweenFrames();
        REQUIRE(games.writer.saves == before + 1);
        CHECK(timers(ReadRecords(games.writer.saved)) == saved);
        CHECK(read(publish()) == saved);
    }

    SECTION("A shared wait advances the guest once by the native wait step")
    {
        games.host.Time().Choose({1});
        games.Frame(4);
        games.now += 2001; // The guest has no movie, so the host starts after the opening grace period.
        games.Frame(4);
        REQUIRE(clock.driver);
        clock.Step(900);
        clock.local.processSeconds = 1105; // 900 game seconds at TimeScale 20.
        games.Frame(3);
        const auto rested = read(publish());
        CHECK(rested.effects == std::vector<TimedEffect>{{0xfb99a, 0, 205, 1440}});
        CHECK(rested.cooldowns.at(0xe40c9) == 395);
    }

    SECTION("The last host publication carries the remaining timers to solo without a second advance")
    {
        REQUIRE(archive.Publish(games.host, true));
        CHECK(archive.TakeSamples().empty());
        CHECK(timers(archive.Open()) == saved);
    }

    SECTION("A new full sheet starts at receipt and loading the earlier save starts from its own remaining time")
    {
        auto replacement = sheet;
        replacement.personal.effects = {{31, 2, 1, 10}};
        replacement.personal.cooldowns = {{71, 3}};
        games.guest.ReportCharacter(guestId, second, replacement);
        clock.local.processSeconds = 1090;
        games.Frame();
        CHECK(read(publish()) == replacement.personal);
        clock.local.processSeconds = 1091.25f;
        games.Frame();
        const auto current = read(publish());
        CHECK(current.effects == std::vector<TimedEffect>{{31, 2, 2.25f, 10}});
        CHECK(current.cooldowns.at(71) == 1.75f);

        games.Resume(rewindWorld, files);
        clock.local.processSeconds = 9999;
        games.Frame(32);
        REQUIRE(games.guest.Entry().phase == EntryPhase::Ready);
        REQUIRE(games.reader.sheet);
        CHECK(games.reader.sheet->personal == saved);
        clock.local.processSeconds = 10000;
        games.Frame();
        const auto resumed = games.host.PlayingCharacter(ben);
        REQUIRE(resumed);
        REQUIRE(resumed->sheet);
        CHECK(resumed->sheet->personal.cooldowns.at(0xe40c9) == 439);
    }

    SECTION("A repeated report and a practice update cannot restart a timer")
    {
        games.guest.ReportCharacter(guestId, second, sheet);
        games.Frame();
        games.guest.ReportPractice(guestId, second, {{4, 12.f}});
        clock.local.processSeconds = 1100;
        games.Frame();
        const auto beforeLeave = read(publish());
        games.host.Leave(ben);
        clock.local.processSeconds = 6000;
        games.now += 4900000;
        games.Frame(4); // Let the retired copy finish deletion before saving.
        const auto away = read(publish());
        CHECK(away.effects == std::vector<TimedEffect>{{0xfb99a, 0, 200, 1440}});
        CHECK(away.cooldowns == std::map<uint32_t, float>{{0xe40c9, 400}});
        CHECK(away == beforeLeave);
        CHECK(read(pinned) == saved);
        CHECK(read(initial) == personal);
        const auto returning = games.host.SavedCharacters(202);
        REQUIRE(returning.size() == 1);
        REQUIRE(returning.front().sheet);
        CHECK(returning.front().sheet->skills[4].experience == 12.f);
        CHECK(returning.front().sheet->personal == away);
    }
}

TEST_CASE_METHOD(SaveGames, "Sheet reports require the authenticated player, character, current life and all talents",
                 "[records][join][req:features/session:R2]")
{
    brought.account = 202;
    brought.sheet = PlayerSheet("Ben");
    Arrive();
    const auto local = host.PlayingCharacter(ana);
    FakeInventory bag;
    FixtureGame anonymous{world, ana, ana, first, {.inventory = bag}};
    REQUIRE(anonymous.Join(ana, {first}, {}, hostId));
    anonymous.ReportCharacter(hostId, first, PlayerSheet("Anonymous"));
    anonymous.UpdateAt(now);
    REQUIRE(anonymous.PlayingCharacter(ana));
    CHECK_FALSE(anonymous.PlayingCharacter(ana)->sheet);
    host.ReportCharacter(guestId, second, PlayerSheet("Wrong sender"));
    guest.ReportCharacter(hostId, second, PlayerSheet("Wrong character"));
    guest.ReportCharacter(guestId, first, PlayerSheet("Wrong actor"));
    Frame();
    CHECK(host.PlayingCharacter(ana) == local);
    const auto before = host.PlayingCharacter(ben);
    REQUIRE(before);
    CHECK(before->sheet == brought.sheet);

    RequestCharacterSheet malformed;
    malformed.id = guestId;
    malformed.body = second;
    malformed.sheet = PlayerSheet("Incomplete");
    malformed.sheet.permanent.erase(32);
    Wire::Buffer bytes;
    Wire::Buffer::Writer out(&bytes);
    Wire::Write(out, world);
    malformed.Serialize(out);
    host.Bind(ben).Receive(bytes.ToString(out.Size()));
    host.UpdateAt(now);
    CHECK(host.PlayingCharacter(ben) == before);

    guest.ReportCharacter(guestId, second, PlayerSheet("Old life"));
    const ActorLife next{second.actor, LifeId{7}};
    host.SetPlayer(ben, {next});
    Frame();
    auto current = host.PlayingCharacter(ben);
    REQUIRE(current);
    CHECK(current->body == next);
    CHECK(current->sheet == brought.sheet);
    current->sheet = PlayerSheet("New life");
    guest.ReportCharacter(guestId, next, *current->sheet);
    Frame();
    CHECK(host.PlayingCharacter(ben) == current);
}

TEST_CASE("A friend leaving during a shared reload cannot cancel another friend's image",
          "[records][join][load][req:features/session:R3][req:features/session:R4]")
{
    FakeInventory bag, other;
    FakeCopies actors, copies;
    FakeSave writing{bag, actors}, reading{other, copies};
    FixtureGame host(world, ana, ana, first, {.inventory = bag, .saves = &writing});
    Game guest(world, ben, ana, second, {.inventory = other, .saves = &reading});
    const Character local{hostId, first, {{goldStack, 55}}, StoryId{34}, 0, true, 101, PlayerSheet("Home")};
    bag.bag = local.bag;
    REQUIRE(host.OpenHost(local, nullptr));
    REQUIRE(host.Join(ben, {second}, {{goldStack, 12}}, guestId));
    REQUIRE(host.Join(cy, {third}, {{goldStack, 24}}, CharacterId{803}));
    auto saved = host.SavePoint();
    REQUIRE(saved);
    const auto when = GENERATE(0, 1, 2, 3);
    if (when == 3)
    {
        const auto wrong = std::ranges::find(saved->characters, CharacterId{803}, &Character::id);
        REQUIRE(wrong != saved->characters.end());
        wrong->sheet = PlayerSheet("Other");
        wrong->account = 303;
    }
    REQUIRE(host.ResumeHost(nextWorld, local, &*saved));
    if (when == 0)
        host.Leave(cy);
    host.BetweenFrames();
    REQUIRE(writing.saves == 1);
    if (when == 1)
        host.Leave(cy);
    host.Files({writing.key, writing.saved});
    FakeInventory thirdBag;
    Game extra(world, cy, ana, third, {.inventory = thirdBag});
    for (int frame = 0; frame < 80; ++frame)
    {
        for (auto& packet : host.Outgoing())
            if (packet.destination == ben)
                guest.Bind(ana).Receive(std::move(packet.bytes));
            else if (packet.destination == cy)
                extra.Bind(ana).Receive(std::move(packet.bytes));
        extra.UpdateAt(0);
        for (auto& packet : extra.Outgoing())
            host.Bind(cy).Receive(std::move(packet.bytes));
        guest.UpdateAt(0);
        guest.BetweenFrames();
        for (auto& packet : guest.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
        host.UpdateAt(0);
        host.BetweenFrames();
    }
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(writing.saves == 1);
    REQUIRE(reading.loads == 1);
    auto records = ReadRecords(reading.loaded);
    REQUIRE(records);
    CHECK(records->player == guestId);
    REQUIRE(records->characters.size() == 1);
    CHECK(records->characters.front().bag.at(goldStack) == 12);
    CHECK(other.bag.at(goldStack) == 12);
    if (when == 3)
        CHECK(extra.Entry().phase == EntryPhase::Failed);
}

TEST_CASE("A coherent ordinary save is reused until a sheet, a reward or the roster changes",
          "[records][join][load][req:features/session:R3]")
{
    FakeInventory bag;
    FixtureGame host(world, ana, ana, first, {.inventory = bag});
    const Character local{hostId, first, {}, {}, 0, true, 101, PlayerSheet("Home")};
    REQUIRE(host.OpenHost(local, nullptr));
    const auto atStart = host.SavingRecords();
    REQUIRE(atStart);
    CHECK(host.SavingRecords() == atStart);
    auto changed = *local.sheet;
    ++changed.level;
    host.ReportCharacter(hostId, first, changed);
    host.UpdateAt(0);
    const auto current = host.SavingRecords();
    REQUIRE(current);
    CHECK(current != atStart);
    CHECK(ReadRecords(*atStart)->characters.front().sheet == local.sheet);
    CHECK(ReadRecords(*current)->characters.front().sheet == changed);
    host.ReportCharacter(hostId, first, changed);
    host.UpdateAt(0);
    CHECK(host.SavingRecords() == current);
    REQUIRE(host.Join(ben, {second}, {{goldStack, 3}}, guestId));
    const auto joined = host.SavingRecords();
    REQUIRE(joined);
    CHECK(joined != current);
    CHECK(ReadRecords(*joined)->characters.size() == 2);
    REQUIRE(host.Grant({kGold, 10}));
    CHECK_FALSE(host.SavingRecords());
    for (int i = 0; i < 5; ++i)
    {
        host.UpdateAt(0);
        host.BetweenFrames();
    }
    const auto given = host.SavingRecords();
    REQUIRE(given);
    const auto saved = ReadRecords(*given);
    REQUIRE(saved);
    CHECK(saved->rewards == std::vector<Gift>{{kGold, 10}});
    CHECK(saved->actors.empty());
    CHECK(saved->characters.at(1).bag.at(goldStack) == 13);
    host.Leave(ben);
    const auto after = host.SavingRecords();
    REQUIRE(after);
    CHECK(after != given);
    CHECK(after == host.SavingRecords());
}

TEST_CASE("After the last guest leaves the next solo save still contains the guest and the party rewards",
          "[save][records][join][req:features/session:R3]")
{
    PartyArchive archive;
    const Character local{hostId, first, {}, {}, 0, true, 101, PlayerSheet("Home")};
    {
        FakeInventory bag;
        FixtureGame host(world, ana, ana, first, {.inventory = bag});
        REQUIRE(host.OpenHost(local, nullptr));
        REQUIRE(archive.Publish(host));
        REQUIRE(host.Join(ben, {second}, {{goldStack, 4}}, guestId));
        REQUIRE(host.Grant({kGold, 9}));
        for (int i = 0; i < 5; ++i)
        {
            host.UpdateAt(0);
            host.BetweenFrames();
        }
        host.Leave(ben);
        REQUIRE(archive.Publish(host));
    }

    const auto soloSave = archive.Current();
    REQUIRE(soloSave);
    archive.Replace({});
    CHECK_FALSE(archive.Open());
    archive.Replace(soloSave);
    const auto loaded = archive.Open();
    REQUIRE(loaded);
    FakeInventory returned;
    Game next(nextWorld, ana, ana, first, {.inventory = returned});
    REQUIRE(next.OpenHost(local, &*loaded));
    const auto updated = next.SavePoint();
    REQUIRE(updated);
    CHECK(updated->rewards == std::vector<Gift>{{kGold, 9}});
    const auto saved = std::ranges::find(updated->characters, guestId, &Character::id);
    REQUIRE(saved != updated->characters.end());
    CHECK(saved->bag.at(goldStack) == 13);
    CHECK(saved->receivedThrough == 1);
}

TEST_CASE("An ordinary save sees guest pickups, bag reports and purchases without a roster change",
          "[records][join][load][req:features/session:R3]")
{
    ShopGames shop({}, {{goldStack, 10}});
    auto& party = shop.party;
    const auto before = party.host.SavingRecords();
    REQUIRE(before);
    shop.Open({{plainMug, 1}, {goldStack, 10}});
    CHECK(party.host.SavingRecords() == before);
    SECTION("Pickup")
    {
        Tap(party.guest);
    }
    SECTION("A new native stack")
    {
        party.away.bag[plainMug] = 1;
        party.guest.Items().StackChanged(mug);
    }
    SECTION("Purchase")
    {
        shop.Press(party.guest, HolderActions::Take, 7, 10);
    }
    party.Settle();
    const auto after = party.host.SavingRecords();
    REQUIRE(after);
    CHECK(after != before);
    const auto records = ReadRecords(*after);
    REQUIRE(records);
    REQUIRE(records->characters.size() == 2);
    const auto& guest = records->characters.back();
    CHECK(guest.body == second);
    CHECK(guest.bag.at(plainMug) == 1);
    CHECK(guest.bag == party.away.bag);
    CHECK(party.host.SavingRecords() == after);
}

TEST_CASE("Ordinary records track lives and reward progress even when every bag stays the same",
          "[records][join][load][req:features/session:R3]")
{
    Party party({{plainMug, 1}}, {{plainMug, 1}});
    const auto before = party.host.SavingRecords();
    REQUIRE(before);
    party.host.SetPlayer(ben, {second, false});
    const auto dead = party.host.SavingRecords();
    REQUIRE(dead);
    const auto atDeath = ReadRecords(*dead);
    REQUIRE(atDeath);
    REQUIRE(atDeath->characters.size() == 2);
    CHECK_FALSE(atDeath->characters.back().alive);
    const ActorLife next{second.actor, LifeId{7}};
    party.host.SetPlayer(ben, {next});
    const auto revived = party.host.SavingRecords();
    REQUIRE(revived);
    const auto atRevival = ReadRecords(*revived);
    REQUIRE(atRevival);
    REQUIRE(atRevival->characters.size() == 2);
    CHECK(atRevival->characters.back().body == next);
    CHECK(atRevival->characters.back().alive);
    const Gift duplicate{mug, 1, true};
    REQUIRE(party.host.Grant(duplicate));
    const auto granted = party.host.SavingRecords();
    REQUIRE(granted);
    REQUIRE(granted != revived);
    const auto records = ReadRecords(*granted);
    REQUIRE(records);
    REQUIRE(records->characters.size() == 2);
    CHECK(records->rewards == std::vector{duplicate});
    for (const auto& character : records->characters)
    {
        CHECK(character.receivedThrough == 1);
        CHECK(character.bag.at(plainMug) == 1);
    }
}

TEST_CASE_METHOD(PlaybackGames, "Motion keeps the ordinary record while a pending bag read withholds it",
                 "[records][join][load][req:features/session:R3]")
{
    const auto before = host.SavingRecords();
    REQUIRE(before);
    home.player = Location{hall, 10};
    Frames(3);
    now += 40;
    home.player->x = 50;
    host.SetPlayer(ana, {first});
    Frames(3);
    const auto* moved = guest.Movement().Current(first.actor);
    REQUIRE(moved);
    REQUIRE(moved->latest.place == *home.player);
    CHECK(host.SavingRecords() == before);
    homeBag.reader = true;
    host.Items().StackChanged(mug);
    Frame();
    CHECK_FALSE(host.SavingRecords());
    homeBag.reader = false;
    Frame();
    CHECK(host.SavingRecords() == before);
}

TEST_CASE_METHOD(SaveGames, "A newly installed guest can reopen the first portable snapshot and replace it after play",
                 "[records][join][portable][req:features/session:R2]")
{
    brought.account = 202;
    brought.sheet = PlayerSheet("Ben");
    Arrive();
    auto admitted = host.PlayingCharacter(ben);
    REQUIRE(admitted);
    REQUIRE(admitted->sheet);

    const CharacterDirectory disk;
    const auto save = [&](const Character& current, ProgressFile state) {
        const auto work = DecideProgress(*admitted, *admitted->sheet, current, false, state);
        REQUIRE(work);
        REQUIRE(work->store);
        CHECK(current.lastWorld == host.Story());
        REQUIRE(disk.files.Store(current));
        const LocalCharacters reopened(disk.directory);
        CHECK(reopened.Load(current.account) == std::vector<Character>{current});
    };

    save(*admitted, ProgressFile::New);
    REQUIRE(host.Grant({token, 2}));
    Frame(3);
    const auto changed = host.PlayingCharacter(ben);
    REQUIRE(changed);
    REQUIRE(changed->bag != admitted->bag);
    save(*changed, ProgressFile::Saved);
}

TEST_CASE_METHOD(TransportGames, "A silent guest hunger change reaches the host's published save during play",
                 "[records][progress][scripts][transport][req:party/each-players-own:R9]")
{
    Connect();
    auto& native = visitor.native;
    REQUIRE(native.stored);
    REQUIRE(visitor.files.sheet);
    const auto player = guest.Playing()->Items().Status()->player;
    const auto id = native.stored->id;
    auto& scripts = visitor.files.sheet->personal.scripts;
    auto& hunger = scripts[0xfe000894];
    hunger.fields = {{"needs", "stage", FieldKind::Integer, 1}, {"needs", "age", FieldKind::ElapsedDays, 0}};
    hunger.clocksKnown = true;
    hunger.game = {500, true};
    auto expected = scripts;
    const auto accepted = [&] {
        const auto current = host.Playing()->PlayingCharacter(player);
        return current && current->sheet && current->sheet->personal.scripts == expected;
    };

    // A new binding needs a full report to establish its slots. Use the already scheduled native read.
    ++native.revision;
    Step();
    CHECK(native.scriptReads == 0);
    CHECK_FALSE(accepted());
    now += 10000;
    ++native.revision;
    Until(accepted);
    REQUIRE(native.writes == 1);
    REQUIRE(native.scriptReads == 0);
    const auto reads = native.progressReads;
    hunger.fields.back().bits = std::bit_cast<uint32_t>(0.25f);
    hunger.game.ticks = 250;
    now += 10000;
    Step();
    REQUIRE(native.scriptReads == 1);
    CHECK(native.progressReads == reads);
    CHECK(accepted());

    ++hunger.fields.front().bits; // No menu, skill use or new registration.
    ++expected.at(0xfe000894).fields.front().bits;
    now += 9998;
    Step();
    CHECK(native.scriptReads == 1);
    CHECK_FALSE(accepted());
    Step();
    Until(accepted);
    CHECK(native.scriptReads == 2);
    CHECK(native.progressReads == reads);
    CHECK(native.writes == 1);
    REQUIRE(native.stored->sheet);
    CHECK(native.stored->sheet->personal.scripts.empty());
    const auto saved = local.native.archive.Open();
    REQUIRE(saved);
    const auto row = std::ranges::find(saved->characters, id, &Character::id);
    REQUIRE(row != saved->characters.end());
    REQUIRE(row->sheet);
    CHECK(row->sheet->personal.scripts == expected); // The last full report still owns both clocks.

    ++hunger.fields.front().bits;
    ++expected.at(0xfe000894).fields.front().bits;
    ++native.revision; // A coincident event should also use the row path.
    now += 10000;
    Until(accepted);
    CHECK(native.scriptReads == 2);
    CHECK(native.progressReads == reads + 1);
    CHECK(native.writes == 1);
    CHECK(local.native.scriptReads == 0);

    // Sneak practice and a needs update can both fall due on one quiet frame.
    ++native.skillUses;
    visitor.files.sheet->skills[9].experience = 0.25f;
    ++hunger.fields.front().bits;
    ++expected.at(0xfe000894).fields.front().bits;
    now += 10000;
    Until(accepted);
    CHECK(host.Playing()->PlayingCharacter(player)->sheet->skills[9].experience == 0.25f);
    CHECK(native.practiceReads == 1);
    CHECK(native.scriptReads == 3);
    CHECK(native.progressReads == reads + 1);
    CHECK(native.writes == 1);

    expected = scripts;
    visitor.play.Leave();
    Until([&] { return !host.HasGuests(); });
    REQUIRE(native.writes == 2);
    CHECK(native.stored->sheet->personal.scripts == expected);
    const auto offline = host.Playing()->SavedCharacters(visitor.account);
    REQUIRE(offline.size() == 1);
    REQUIRE(offline.front().sheet);
    CHECK(offline.front().sheet->personal.scripts == expected);
}

TEST_CASE_METHOD(TransportGames, "A script edit between a bag checkpoint and departure cannot undo the final sheet",
                 "[records][progress][scripts][transport][req:party/each-players-own:R9][req:features/session:R4]")
{
    Connect();
    auto& native = visitor.native;
    REQUIRE(visitor.files.sheet);
    auto& sheet = *visitor.files.sheet;
    auto& scripts = sheet.personal.scripts;
    scripts[100].fields = {{"disease", "active", FieldKind::Boolean, 0}};
    ++sheet.level;
    ++native.revision;
    const auto player = guest.Playing()->Items().Status()->player;
    const auto reported = [&] {
        const auto current = host.Playing()->PlayingCharacter(player);
        return current && current->sheet && current->sheet->personal.scripts == scripts;
    };
    Until(reported);
    REQUIRE(native.writes == 2);

    scripts.at(100).fields.front().bits = 1;
    there.bag[goldStack] = 2;
    ++native.revision;
    Step();
    REQUIRE(native.writes == 3);
    REQUIRE(native.stored->sheet->personal.scripts == scripts);
    CHECK_FALSE(reported());
    auto expected = scripts;
    SECTION("The binding is busy at departure before the next sample")
    {
        scripts.clear();
    }
    SECTION("The sample confirmed a reversal before the binding became busy")
    {
        scripts.at(100).fields.front().bits = 0;
        expected = scripts;
        now += 10000;
        Step();
        REQUIRE(native.scriptReads == 1);
        CHECK(reported());
        scripts.clear();
    }
    SECTION("The guest has posted a newer row")
    {
        now += 10000;
        Step();
        REQUIRE(native.scriptReads == 1);
        SECTION("Leave before the queued edit is flushed")
        {
            scripts.at(100).fields.front().bits = 0;
            expected = scripts;
        }
        SECTION("Revert after the host accepted the row")
        {
            Until(reported);
            scripts.at(100).fields.front().bits = 0;
            expected = scripts;
        }
        SECTION("A busy binding during the exit read")
        {
            Until(reported);
            scripts.clear();
        }
    }
    visitor.play.Leave();
    Until([&] { return !host.HasGuests(); });
    const auto offline = host.Playing()->SavedCharacters(visitor.account);
    REQUIRE(offline.size() == 1);
    REQUIRE(offline.front().sheet);
    const auto& final = offline.front().sheet->personal.scripts;
    CHECK(final == expected);
    CHECK(native.stored->sheet->personal.scripts == final);
}

TEST_CASE_METHOD(TransportGames, "An incomplete script checkpoint waits for the next sample without erasing progress",
                 "[records][progress][scripts][transport][req:party/each-players-own:R9]")
{
    Connect();
    auto& native = visitor.native;
    REQUIRE(native.stored);
    REQUIRE(visitor.files.sheet);
    const auto installed = native.stored;
    auto& sheet = *visitor.files.sheet;
    sheet.personal.scripts[100].fields.push_back({"disease", "active", FieldKind::Boolean, 1});

    native.readable = false;
    now += 10000;
    Step();
    CHECK(native.scriptReads == 1);
    CHECK(native.progressReads == 1);
    native.readable = true;
    const auto base = std::exchange(sheet.base, {}); // The VM is readable before the rest of the sheet.
    now += 10000;
    Step();
    CHECK(native.progressReads == 2);
    sheet.base = base;
    now += 500;
    Step();
    CHECK(native.scriptReads == 2);
    CHECK(native.progressReads == 2);
    CHECK(native.stored == installed);
    CHECK(native.writes == 1);

    now += 10000;
    Step();
    const auto player = guest.Playing()->Items().Status()->player;
    Until([&] {
        const auto current = host.Playing()->PlayingCharacter(player);
        return current && current->sheet && current->sheet->personal.scripts == sheet.personal.scripts;
    });
    CHECK(native.stored == installed);
    CHECK(native.progressReads == 3);
    CHECK(native.writes == 1);
}

TEST_CASE_METHOD(TransportGames, "A guest skips timer-only writes during play and captures the final values on exit",
                 "[records][progress][transport][session-exit][req:features/session:R2][req:features/session:R4]")
{
    const CharacterDirectory disk;
    auto& native = visitor.native;
    native.disk = &disk.files;
    there.bag[goldStack] = 7;
    Connect();
    REQUIRE(visitor.files.sheet);
    const auto installed = disk.files.Load(visitor.account);
    REQUIRE(installed.size() == 1);
    auto expected = installed.front();
    CHECK(expected.sheet == visitor.files.sheet);
    CHECK(expected.bag == there.bag);
    REQUIRE(native.writes == 1);

    auto& personal = visitor.files.sheet->personal;
    personal.effects = {{18, 0, 1, 30}};
    personal.cooldowns = {{25, 20}};
    personal.damage[0] = -12;
    now += 3000;
    Step();
    CHECK(native.progressReads == 1);
    ++native.revision; // An unrelated menu event does not warrant writing timer changes.
    Step();
    CHECK(native.writes == 1);
    now += 10000;
    Step();
    CHECK(disk.files.Load(visitor.account) == installed);
    CHECK(native.progressReads == 2);
    CHECK(native.writes == 1);
    CHECK(local.native.progressReads == 0);

    personal.effects.front().elapsed = 8;
    personal.cooldowns.clear();
    personal.damage[0] = -4;
    expected.sheet = visitor.files.sheet;
    visitor.play.Leave();
    Step();
    CHECK_FALSE(guest.InParty());
    CHECK(LocalCharacters(disk.directory).Load(visitor.account) == std::vector{expected});
}

TEST_CASE_METHOD(TransportGames, "An unchanged guest verifies the actual file before disconnecting",
                 "[records][progress][transport][session-exit][req:features/session:R2][req:features/session:R4]")
{
    const CharacterDirectory disk;
    auto& native = visitor.native;
    native.disk = &disk.files;
    Connect();
    const auto installed = disk.files.Load(visitor.account);
    REQUIRE(installed.size() == 1);
    int writes = 1;
    SECTION("The matching file needs no rewrite")
    {
        REQUIRE(disk.files.Matches(installed.front()));
    }
    SECTION("The file disappeared")
    {
        REQUIRE(std::filesystem::remove_all(disk.directory) > 0);
        ++writes;
    }
    SECTION("A different valid record replaced it")
    {
        auto older = installed.front();
        ++older.sheet->level;
        REQUIRE(disk.files.Store(older));
        ++writes;
    }
    visitor.play.Leave();
    Step();
    CHECK_FALSE(guest.InParty());
    CHECK(native.checks == 1);
    CHECK(native.writes == writes);
    CHECK(disk.files.Load(visitor.account) == installed);
}

TEST_CASE_METHOD(TransportGames, "A newer guest checkpoint has its own retry after the previous write failed",
                 "[records][progress][transport][req:features/session:R2][req:features/session:R4]")
{
    const CharacterDirectory disk;
    auto& native = visitor.native;
    Connect();
    REQUIRE(visitor.files.sheet);
    native.disk = &disk.files;
    REQUIRE(std::ofstream(disk.directory).good()); // Block writes to this game's temporary character directory.
    const auto writes = native.writes;
    auto& sheet = *visitor.files.sheet;
    ++sheet.perkPoints;
    ++native.revision;
    Step();
    REQUIRE(native.writes == writes + 1);

    // A new observation takes precedence over retrying the earlier file.
    ++sheet.perkPoints;
    ++native.revision;
    Step();
    REQUIRE(native.writes == writes + 2);
    const auto expected = sheet.perkPoints;
    const auto reads = native.progressReads;
    SECTION("Clearing the block lets the newer snapshot retry and save")
    {
        REQUIRE(std::filesystem::remove(disk.directory));
        Step();
        CHECK(native.progressReads == reads);
        CHECK(native.writes == writes + 3);
    }
    SECTION("An exhausted retry stops writing on quiet frames until exit")
    {
        Step();
        CHECK(native.progressReads == reads);
        CHECK(native.writes == writes + 3);

        REQUIRE(std::filesystem::remove(disk.directory));
        Step();
        CHECK(native.progressReads == reads);
        CHECK(native.writes == writes + 3);
        CHECK(disk.files.Load(visitor.account).empty());

        visitor.play.Leave();
        Step();
        CHECK_FALSE(guest.InParty());
        CHECK(native.progressReads == reads + 1);
        CHECK(native.writes == writes + 4);
    }
    CHECK(local.native.writes == 0);
    CHECK(native.notices.empty());
    const auto records = disk.files.Load(visitor.account);
    REQUIRE(records.size() == 1);
    REQUIRE(records.front().sheet);
    CHECK(records.front().sheet->perkPoints == expected);
}

TEST_CASE_METHOD(TransportGames, "An unreadable player or failed guest write warns without trapping a guest",
                 "[records][progress][transport][session-exit][req:features/session:R2][req:features/session:R4]")
{
    const CharacterDirectory disk;
    auto& native = visitor.native;
    native.disk = &disk.files;
    Connect();
    REQUIRE(visitor.files.sheet);
    visitor.files.sheet->personal.damage[0] = -21;
    const bool blocked = GENERATE(false, true);
    if (blocked)
    {
        REQUIRE(std::filesystem::remove_all(disk.directory) > 0);
        REQUIRE(std::ofstream(disk.directory).good()); // A regular file blocks directory creation even as root.
    }
    else
        native.readable = false;

    visitor.play.Leave();
    Step();
    CHECK_FALSE(guest.InParty());
    REQUIRE(native.notices.size() == 1);
    CHECK(native.notices.front() ==
          ProgressNotice(blocked ? ProgressResult::WriteFailed : ProgressResult::Unavailable));
    Until([&] { return guest.Closed() && !host.HasGuests(); });
    CHECK(native.writes == (blocked ? 2 : 1));
}

TEST_CASE_METHOD(SaveGames, "Ordinary loads keep an unreadable WRLD for solo saves and refuse hosting",
                 "[records][load][req:features/session:R3]")
{
    auto& loads = reader.observations;
    const auto& archive = loads.Archive();
    const auto original = host.SavingRecords();
    REQUIRE(original);
    const auto ordinary = [&](WorldRecord aRecord) {
        return loads
            .Pump({{LoadEvent::Started, "Manual.ess"},
                   {LoadEvent::Preparing},
                   {LoadEvent::Revert},
                   {.kind = LoadEvent::Records, .record = std::move(aRecord)},
                   {LoadEvent::World},
                   {LoadEvent::Finished, {}, true}},
                  {.ready = true})
            .ordinary;
    };
    REQUIRE(ordinary({original}) == LoadResult::Loaded);
    REQUIRE(archive.Open());
    CHECK(archive.Current() == original);
    const auto refused =
        loads.Pump({{LoadEvent::Started, "Other.ess"}, {LoadEvent::Revert}, {LoadEvent::Finished, {}, true}}, {});
    CHECK(refused.ordinary == LoadResult::Refused);
    CHECK(archive.Current() == original);

    SECTION("Late activity keeps the last complete party and warns only when loading the affected save")
    {
        const auto update = loads.Pump({{LoadEvent::Started, "Late.ess"}, {LoadEvent::Preparing},
                                        {.kind = LoadEvent::Records, .record = {original, kInterruptedWorldVersion}},
                                        {LoadEvent::World}, {LoadEvent::Finished, {}, true}}, {.ready = true});
        REQUIRE(update.ordinary == LoadResult::Loaded);
        CHECK(update.recoveredParty);
        CHECK_FALSE(loads.Pump({}, {.ready = true}).recoveredParty);
        CHECK_FALSE(loads.InvalidRecords());
        CHECK(archive.Current() == original);
        CHECK(archive.Open());
        CHECK(archive.Solo().version == kWorldRecordVersion);
    }
    SECTION("Incompatible or damaged party records block cooperative play")
    {
        WorldRecord unreadable{original};
        SECTION("A marker cannot make a damaged record playable")
        {
            unreadable = {std::make_shared<const std::string>("broken"), kInterruptedWorldVersion};
        }
        SECTION("A future WRLD version, even with a readable payload")
        {
            ++unreadable.version;
        }
        SECTION("A damaged payload inside a complete WRLD")
        {
            unreadable.bytes = std::make_shared<const std::string>("broken");
        }
        CHECK(ordinary(unreadable) == LoadResult::Failed);
        CHECK(loads.InvalidRecords());
        CHECK_FALSE(archive.Open());
        CHECK_FALSE(archive.Current());
        CHECK(archive.Solo().bytes == unreadable.bytes);
        CHECK(archive.Solo().version == unreadable.version);
        reader.identity = {42, false};
        CHECK_FALSE(reader.BackUp());
        CHECK(reader.saves == 0);
        CHECK(reader.identitySelections == 0);
        CHECK_FALSE(loads.ChangingWorld());
        CHECK(ordinary({}) == LoadResult::Loaded);
        CHECK_FALSE(loads.InvalidRecords());
        CHECK_FALSE(archive.Solo().bytes);
    }
}

TEST_CASE_METHOD(SaveGames, "A held host can finish a long load or return to the main menu without a world",
                 "[records][load][req:features/session:R3]")
{
    auto& loads = reader.observations;
    loads.Archive().Replace(host.SavingRecords());
    REQUIRE(loads.Pump({{LoadEvent::Started, "Manual.ess"}, {LoadEvent::Preparing}}, {now}).ordinary ==
            LoadResult::Reverting);
    CHECK_FALSE(loads.Archive().Current());
    now += 300000;
    CHECK(loads.Pump({}, {now}).ordinary == LoadResult::Reverting);
    CHECK(loads.ChangingWorld());
    SECTION("Return to the menu")
    {
        CHECK(loads.Pump({}, {.now = now, .mainMenu = true}).ordinary == LoadResult::Failed);
    }
    SECTION("The native call returned but the player never became usable")
    {
        CHECK(loads.Pump({{LoadEvent::Finished, {}, true}, {LoadEvent::World}}, {now}).ordinary ==
              LoadResult::Reverting);
        CHECK(loads.Pump({}, {now + 1000}).ordinary == LoadResult::Reverting);
        CHECK(loads.Pump({}, {now + 180000}).ordinary == LoadResult::Failed);
    }
    SECTION("A save predating the mod has no co-save callback")
    {
        CHECK(loads.Pump({{LoadEvent::Finished, {}, true}, {LoadEvent::World}}, {now, true}).ordinary ==
              LoadResult::Loaded);
    }
    CHECK_FALSE(loads.ChangingWorld());
    CHECK(loads.Pump({}, {now}).ordinary == LoadResult::Playing);
}

TEST_CASE_METHOD(SaveGames, "A private backup restores only the original archive after matching the loaded WRLD",
                 "[records][load][join][save-identity][req:features/session:R2][req:features/session:R3]")
{
    auto& loads = reader.observations;
    const auto records = host.SavingRecords();
    REQUIRE(records);
    const auto original = GENERATE(false, true) ? records : nullptr;
    loads.Archive().Replace(original);
    const auto identity = GENERATE(SaveIdentity{}, SaveIdentity{0, true}, SaveIdentity{42, false},
                                   SaveIdentity{42, true});
    reader.identity = reader.display = identity;
    reader.gameModded = identity.id ? identity.modded : !identity.modded;
    REQUIRE(reader.BackUp());
    CHECK(reader.identitySelections == 0);
    CHECK(loads.HasBackup());
    CHECK(loads.Pump({{LoadEvent::Revert}}, {}).ordinary == LoadResult::Playing);
    CHECK_FALSE(loads.Archive().Current());
    // Creation can replace the player without loading a file. The solo backup still belongs to the first game.
    reader.identity = reader.display = {88, !reader.gameModded};
    CHECK_FALSE(reader.BackUp());
    CHECK(reader.identitySelections == 0);
    CHECK(reader.saves == 1);
    const auto restore = [&](bool aIdle) {
        return loads.RestoreBackup(reader, aIdle, 1000, reader);
    };
    CHECK(restore(false) == LoadResult::Pending);
    CHECK(reader.loads == 0);
    REQUIRE(restore(true) == LoadResult::Pending);
    REQUIRE(loads.Transferring());
    CHECK(ReadCoSave(reader.loaded.coSave) == (original ? *original : "Solo"));
    const auto wrong = GENERATE(false, true);
    if (wrong)
    {
        auto other = ProjectCoSave(reader.loaded.coSave, "wrong record");
        REQUIRE(other);
        reader.loaded.coSave = std::move(*other);
    }
    const auto restored = reader.FinishLoad();
    CHECK_FALSE(restored.transfer);
    CHECK(restored.ordinary == LoadResult::Playing);
    CHECK(reader.identity == SaveIdentity{0, reader.gameModded});
    CHECK(restore(true) == (wrong ? LoadResult::Failed : LoadResult::Loaded));
    CHECK(reader.loads == 1);
    CHECK_FALSE(loads.Transferring());
    CHECK_FALSE(loads.Displaced());
    CHECK_FALSE(loads.TakeGuest());
    CHECK(loads.Archive().Solo().bytes == (wrong ? nullptr : original));
    CHECK(reader.identitySelections == (wrong ? 0 : 1));
    if (!wrong)
    {
        CHECK(reader.identity == identity);
        CHECK(reader.display == identity);
    }
    loads.EndVisit();
    CHECK_FALSE(loads.HasBackup());
    const auto recovery = loads.TakeRecovery();
    REQUIRE(recovery.size() == (wrong ? 1u : 0u));
    if (wrong)
    {
        CHECK(recovery.front().identity == identity);
        CHECK(ReadCoSave(recovery.front().files.coSave) == (original ? *original : "Solo"));
    }
}

TEST_CASE_METHOD(SaveGames, "An ordinary load cannot inherit a return to a different solo game",
                 "[records][load][join][req:features/session:R2]")
{
    auto& loads = reader.observations;
    reader.identity = {23, true};
    REQUIRE(reader.BackUp());
    const auto update = loads.Pump({{LoadEvent::Started, "other.ess"}, {LoadEvent::Preparing},
                                    {LoadEvent::World}, {LoadEvent::Finished, {}, true}},
                                   {.ready = true});
    REQUIRE(update.ordinary == LoadResult::Loaded);
    CHECK_FALSE(loads.HasBackup());
    CHECK(reader.loads == 0);
}

TEST_CASE_METHOD(SaveGames, "A transferred projection belongs only to its visit, even across a late completion",
                 "[records][load][join][req:features/session:R2]")
{
    auto& loads = reader.observations;
    const auto original = host.SavingRecords();
    REQUIRE(original);
    loads.Archive().Replace(original);
    Arrive();
    CHECK(loads.Displaced());
    const auto selected = loads.TakeGuest();
    REQUIRE(selected);
    CHECK(selected->id == guestId);
    CHECK_FALSE(loads.TakeGuest());
    CHECK(loads.Archive().Current() == original);
    loads.EndVisit();
    CHECK_FALSE(loads.Displaced());

    const auto pair = reader.loaded;
    reader.result = LoadResult::Pending;
    REQUIRE(reader.Load(reader.key, pair) == LoadResult::Pending);
    const auto started =
        loads.Pump({{LoadEvent::Started, std::string(FakeSave::kFile)}, {LoadEvent::Preparing}}, {.attached = true});
    REQUIRE(started.transfer);
    CHECK(started.transfer->result == LoadResult::Reverting);
    CHECK(loads.Displaced());
    CHECK_FALSE(loads.Pump({}, {.now = 300000}).transfer);
    REQUIRE(loads.Transferring());
    const WorldRecord record{std::make_shared<const std::string>(ReadCoSave(pair.coSave).value())};
    const auto ended = loads.Pump({{LoadEvent::Revert},
                                   {.kind = LoadEvent::Records, .record = record},
                                   {LoadEvent::World},
                                   {LoadEvent::Finished, {}, true}},
                                  {.now = 300001, .ready = true, .attached = true});
    CHECK_FALSE(ended.transfer);
    CHECK(ended.ordinary == LoadResult::Playing);
    CHECK_FALSE(loads.Transferring());
    CHECK_FALSE(loads.TakeGuest());
    CHECK(loads.Archive().Current() == original);
    CHECK(loads.Pump({{.kind = LoadEvent::Records, .record = record}}, {}).ordinary == LoadResult::Playing);
    CHECK(loads.Archive().Current() == original);
}

TEST_CASE_METHOD(TransportGames, "A guest's last progress report reaches the host before the seat is retired",
                 "[records][transport][session-exit][req:features/session:R2][req:features/session:R4]")
{
    Connect();
    REQUIRE(visitor.files.sheet);
    visitor.files.sheet->level = 23;
    visitor.play.Leave();
    Until([&] { return !host.HasGuests(); });
    const auto saved = host.Playing()->SavedCharacters(visitor.account);
    REQUIRE(saved.size() == 1);
    REQUIRE(saved.front().sheet);
    CHECK(saved.front().sheet->level == 23);
}

TEST_CASE_METHOD(TransportGames, "A vanished host cannot hold a guest waiting for the final progress report",
                 "[records][transport][session-exit][req:features/session:R4]")
{
    Connect();
    REQUIRE(visitor.files.sheet);
    visitor.files.sheet->level = 24;
    visitor.play.Leave();
    visitor.Frame(++now);
    CHECK_FALSE(guest.InParty());
    REQUIRE(visitor.native.stored);
    CHECK(visitor.native.stored->sheet == visitor.files.sheet);
    now += 2001;
    visitor.Frame(now);
    CHECK(guest.Closed());
}

TEST_CASE_METHOD(TransportGames, "Practice below a skill rank reaches the host without rewriting the guest file",
                 "[records][progress][transport][req:party/each-players-own:R1][req:party/each-players-own:R5]")
{
    const CharacterDirectory disk;
    auto& native = visitor.native;
    native.disk = &disk.files;
    Connect();
    const auto id = guest.Playing()->Items().Status()->player;
    const auto owner = host.Playing()->PlayingCharacter(PlayerId{1});
    REQUIRE(owner);
    REQUIRE(visitor.files.sheet);
    auto& sneak = visitor.files.sheet->skills[9];
    sneak.experience = 0.25f;
    ++native.skillUses;
    Step();
    CHECK(native.writes == 1);
    CHECK(native.practiceReads == 1);
    const auto reads = native.progressReads;
    for (int i = 0; i < 40; ++i)
    {
        sneak.experience += 0.125f;
        ++native.skillUses;
        Step();
    }
    CHECK(native.progressReads == reads);
    now += 5000;
    Until([&] {
        const auto saved = host.Playing()->PlayingCharacter(id);
        return saved && saved->sheet && saved->sheet->skills[9] == sneak;
    });
    CHECK(native.practiceReads == 2);
    CHECK(native.progressReads == reads);
    CHECK(native.writes == 1);
    now += 10000;
    Step();
    CHECK(native.practiceReads == 2);
    CHECK(native.progressReads == reads);
    CHECK(host.Playing()->PlayingCharacter(PlayerId{1})->sheet == owner->sheet);

    // The next ordinary trigger persists the whole character, including the previous practice.
    ++native.revision;
    Step();
    const auto stored = disk.files.Load(visitor.account);
    REQUIRE(stored.size() == 1);
    CHECK(stored.front().sheet->skills[9] == sneak);
    CHECK(native.writes == 2);
    CHECK(native.progressReads == reads + 1);
}

TEST_CASE_METHOD(SaveGames, "A queued removal cannot put the host's perk on the joining player's first sheet",
                 "[join][records][perks][req:party/each-players-own:R1][req:features/session:R2]")
{
    brought.account = 202;
    auto& own = brought.sheet.emplace(PlayerSheet("Bryn"));
    own.level = 24;
    own.experience = 37.25f;
    own.threshold = 302;
    own.skills[2] = {77, 22.25f, 125, 1};
    own.values[8] = 77;
    own.perks = {{72, 1}, {73, 2}};
    own.perkPoints = 3;
    own.spells = {55, 56};
    own.permanent[24] = 170;
    own.personal.training = 3;
    reader.inheritedSheet = PlayerSheet("Ana");
    reader.inheritedSheet.perks = {{71, 2}, {72, 2}};
    reader.inheritedSheet.spells = {54, 55};
    reader.deferPerkRemoval = true;
    REQUIRE(host.Enter(ben, brought));
    Frame(4);
    PickUp();
    Frame(14);
    REQUIRE(reader.sheet);
    REQUIRE(reader.sheet->perks.contains(71));
    CHECK_FALSE(guest.AcceptingInput());
    CHECK(std::ranges::count(reader.calls, "finish") == 0);
    SECTION("Skyrim finishes the removal after a ten-second loading frame")
    {
        now += 10000;
        Frame();
        REQUIRE(guest.Entry().phase != EntryPhase::Failed);
        CHECK_FALSE(guest.AcceptingInput());
        reader.sheet->perks.erase(71);
        Frame(12);
        REQUIRE(guest.Entry().phase == EntryPhase::Ready);
        CHECK(ReadCharacter(reader).sheet == own);
        CHECK(std::ranges::count(reader.calls, "finish") == 1);
    }
    SECTION("A stuck removal ends the join with a reason")
    {
        reader.talentNames[71] = "Armsman";
        Frame(120);
        CHECK(guest.Entry().phase == EntryPhase::Failed);
        CHECK(guest.LoadProblem().contains("removing perk Armsman (0x00000047)"));
    }
    SECTION("An unnamed spell still identifies the stuck form")
    {
        reader.sheet->perks.erase(71);
        std::erase(reader.sheet->spells, 56u);
        Frame(120);
        CHECK(guest.Entry().phase == EntryPhase::Failed);
        CHECK(guest.LoadProblem().contains("adding spell 0x00000038"));
    }
    CHECK(std::ranges::count(reader.calls, "talents") == 1);
}

TEST_CASE_METHOD(TransportGames, "A guest can play its changed character from the local file in a different world",
                 "[records][progress][transport][join][req:features/session:R2][req:party/each-players-own:R1]"
                 "[req:party/each-players-own:R2][req:party/each-players-own:R6]")
{
    const CharacterDirectory disk;
    visitor.native.disk = &disk.files;
    Connect();
    REQUIRE(visitor.files.sheet);
    auto& changed = *visitor.files.sheet;
    changed.name = "Runa";
    changed.base = "selected race and face";
    changed.tints = {{"tint.dds", .75f, 0xab123456, 1}};
    changed.weight = 13;
    ++changed.level;
    changed.experience = 12.5f;
    changed.threshold = 120;
    changed.skills[17] = {32, 2.25f, 81, 1};
    changed.values[23] = 32;
    changed.permanent[26] += 10;
    changed.permanent[32] += 5;
    changed.perks[0xfe123456] = 2;
    changed.perkPoints = 1;
    changed.spells = {51};
    changed.personal.leftSpell = 51;
    changed.personal.firstPerson = true;
    changed.personal.training = 2;
    changed.personal.damage[2] = -9;
    changed.personal.effects = {{18, 0, 7.25f, 60}};
    changed.personal.cooldowns = {{25, 20}};
    const auto expected = changed;
    ++visitor.native.revision;
    Step();
    visitor.play.Leave();
    Until([&] { return !host.HasGuests(); });

    TransportGames destination;
    auto& joining = destination.visitor;
    destination.Host(nextWorld);
    destination.Dial(joining);
    destination.Until([&] { return joining.net.Offer().has_value(); });
    const auto& offer = *joining.net.Offer();
    const auto records = LocalCharacters(disk.directory).Load(joining.account);
    REQUIRE(records.size() == 1);
    REQUIRE(records.front().lastWorld != offer.story);
    REQUIRE(records.front().sheet == expected);
    const auto rows = Choices(offer, records, nullptr, nullptr);
    REQUIRE(rows.size() == 1);
    REQUIRE(rows.front().source == CharacterSourceRow::Local);
    CHECK(rows.front().shown.name == expected.name);
    CHECK(rows.front().shown.level == expected.level);
    const auto pick = Pick(rows.front(), offer, records, nullptr, nullptr);
    REQUIRE(pick);
    joining.files.inheritedSheet.personal.leftSpell = 52;
    REQUIRE(joining.net.Choose(*pick));
    joining.play.Selected();
    destination.Until([&] { return joining.net.InParty(); });
    CHECK(ReadCharacter(joining.files).sheet == expected);
    CHECK(joining.files.selections == std::vector<Personal::Selection>{{0, 0}, {0, 51}});
    CHECK(joining.files.casts == std::vector<uint32_t>{18});
    CHECK(joining.files.deltas.damage[2] == -9);
    CHECK(joining.files.deltas.firstPerson == true);
}

TEST_CASE("The host accepts only a complete character record with understood personal quest fields",
          "[records][save][scripts][req:features/session:R2][req:party/each-players-own:R9]")
{
    FakeInventory bag;
    Game host(world, ana, ana, first, {.inventory = bag});
    Character local{hostId, first, {}, {}, 0, true, 101, PlayerSheet("Ana")};
    auto& personal = local.sheet->personal;
    personal.counters[0xeafd6] = 1;
    auto& quest = personal.scripts[0xeafd5];
    quest.clocksKnown = true;
    quest.game = {12000, true};
    quest.fields = {{"playervampirequestscript", "::vampirestatus_var", FieldKind::Integer, 2},
                    {"playervampirequestscript", "::lastfeedtime_var", FieldKind::ElapsedDays,
                     std::bit_cast<uint32_t>(31.5f)},
                    {"playervampirequestscript", "::curerace_var", FieldKind::Race, 0x13746},
                    {"playervampirequestscript", "::unset_var", FieldKind::Race, 0}};
    REQUIRE(host.OpenHost(local, nullptr));
    const auto bytes = host.SavingRecords();
    REQUIRE(bytes);
    auto read = ReadRecords(*bytes);
    REQUIRE(read);
    REQUIRE(read->characters.size() == 1);
    REQUIRE(read->characters.front().sheet == local.sheet);
    for (size_t count = 0; count < bytes->size(); ++count)
    {
        CAPTURE(count);
        CHECK_FALSE(ReadRecords(std::string_view(*bytes).substr(0, count)));
    }
    CHECK_FALSE(ReadRecords(*bytes + "x"));
    read->characters.front().sheet->personal.scripts.at(0xeafd5).fields.front().kind = static_cast<FieldKind>(9);
    CHECK_FALSE(ReadRecords(WriteRecords(*read)));
}
