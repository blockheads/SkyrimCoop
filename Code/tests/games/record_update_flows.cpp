#include <Messages/CharacterSheetMessages.h>
#include <algorithm>
#include <fake/SaveGames.h>
#include <join/PartyArchive.h>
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
    host.Update();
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
    CHECK_FALSE(host.OpenHost(local, &collision));
    CHECK_FALSE(host.PlayingCharacter(ana));
    REQUIRE(host.OpenHost(local, nullptr));
    local.lastWorld = static_cast<StoryId>(world);
    auto oversized = PlayerSheet("Too long");
    oversized.name.resize(65537, 'x'); // A 16-bit wire length would turn this into a valid one-letter name.
    host.ReportCharacter(hostId, first, std::move(oversized));
    host.Update();
    CHECK(host.PlayingCharacter(ana) == local);

    auto changed = *local.sheet;
    changed.level = 12;
    host.ReportCharacter(hostId, first, changed);
    CHECK(host.PlayingCharacter(ana) == local);
    host.Update();
    local.sheet = changed;
    CHECK(host.PlayingCharacter(ana) == local);
    CHECK_FALSE(host.OpenHost(local, nullptr));
}

TEST_CASE_METHOD(SaveGames, "A guest's current sheet reaches the next save and the private roster on leave",
                 "[records][join][save][req:features/session:R2]")
{
    brought.account = 202;
    brought.sheet = PlayerSheet("Ben");
    Arrive();
    CHECK_FALSE(guest.PlayingCharacter(ana));
    CHECK_FALSE(guest.PlayingCharacter(ben));
    auto changed = *brought.sheet;
    changed.skills[4] = {57, 12.5f, 50, 1};
    changed.perks[23] = 1;
    changed.personal.effects.push_back({55, 0, 9, 20});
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
    host.Update();
    CHECK_FALSE(host.PlayingCharacter(ben));
    CHECK(host.SavedCharacters(202) == std::vector<Character>{*expected});
}

TEST_CASE_METHOD(SaveGames, "Sheet reports require the authenticated player, character, current life and all talents",
                 "[records][join][req:features/session:R2]")
{
    brought.account = 202;
    brought.sheet = PlayerSheet("Ben");
    Arrive();
    const auto local = host.PlayingCharacter(ana);
    host.ReportCharacter(hostId, first, PlayerSheet("Anonymous"));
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
    host.Update();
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
    Game host(world, ana, ana, first, {.inventory = bag, .saves = &writing});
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
        extra.Update();
        for (auto& packet : extra.Outgoing())
            host.Bind(cy).Receive(std::move(packet.bytes));
        guest.Update();
        guest.BetweenFrames();
        for (auto& packet : guest.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
        host.Update();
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
    Game host(world, ana, ana, first, {.inventory = bag});
    const Character local{hostId, first, {}, {}, 0, true, 101, PlayerSheet("Home")};
    REQUIRE(host.OpenHost(local, nullptr));
    const auto atStart = host.SavingRecords();
    REQUIRE(atStart);
    CHECK(host.SavingRecords() == atStart);
    auto changed = *local.sheet;
    ++changed.level;
    host.ReportCharacter(hostId, first, changed);
    host.Update();
    const auto current = host.SavingRecords();
    REQUIRE(current);
    CHECK(current != atStart);
    CHECK(ReadRecords(*atStart)->characters.front().sheet == local.sheet);
    CHECK(ReadRecords(*current)->characters.front().sheet == changed);
    REQUIRE(host.Join(ben, {second}, {{goldStack, 3}}, guestId));
    const auto joined = host.SavingRecords();
    REQUIRE(joined);
    CHECK(joined != current);
    CHECK(ReadRecords(*joined)->characters.size() == 2);
    REQUIRE(host.Grant({kGold, 10}));
    CHECK_FALSE(host.SavingRecords());
    for (int i = 0; i < 5; ++i)
    {
        host.Update();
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
        Game host(world, ana, ana, first, {.inventory = bag});
        REQUIRE(host.OpenHost(local, nullptr));
        archive.Replace(host.SavingRecords());
        REQUIRE(host.Join(ben, {second}, {{goldStack, 4}}, guestId));
        REQUIRE(host.Grant({kGold, 9}));
        for (int i = 0; i < 5; ++i)
        {
            host.Update();
            host.BetweenFrames();
        }
        host.Leave(ben);
        archive.Replace(host.SavingRecords());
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
