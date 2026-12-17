#include <array>
#include <catch2/catch.hpp>
#include <join/rules/Arrival.h>
#include <join/rules/Restore.h>
#include <join/rules/Travelers.h>
#include <limits>
#include <party/rules/Rewards.h>

using namespace Coop;

TEST_CASE("A visitor can keep keys from this story's grants and its own retained record", "[join][party-items]")
{
    const StackKey foreign{ItemId{5}}, retained{ItemId{6}}, granted{ItemId{7}};
    auto owned = granted;
    owned.owner = ItemId{11};
    const Bag previous{{retained, 1}};
    Bag brought{{foreign, 1}, {retained, 1}, {owned, 1}, {StackKey{kGold}, 500}};
    const std::array history{Gift{granted.base, 1, true}};
    RetainKeys(brought, &previous, history, {foreign.base, retained.base, granted.base});
    CHECK(brought == Bag{{retained, 1}, {owned, 1}, {StackKey{kGold}, 500}});
}

TEST_CASE("The destination owns reward progress and the guest receives only the selected bag", "[join][rewards]")
{
    const StoryId here{28};
    const ItemId key{12};
    const std::array awards{Gift{kGold, 4}, Gift{key, 1, true}, Gift{kGold, 6}};
    const Character current{
        CharacterId{5}, {SubjectId{3}, LifeId{4}}, {{StackKey{kGold}, 20}, {StackKey{key}, 1}}, StoryId{999}, 77};
    auto saved = current;
    saved.bag = {{StackKey{kGold}, 7}};
    saved.receivedThrough = 1;
    const auto travelled = ResolveCharacter(current, &saved, here, awards, CharacterSource::Joining);
    REQUIRE(travelled);
    CHECK(travelled->bag.at(StackKey{kGold}) == 26);
    CHECK(travelled->bag.at(StackKey{key}) == 1);
    CHECK(travelled->receivedThrough == 3);
    const auto loaded = ResolveCharacter(current, &saved, here, awards, CharacterSource::Carried);
    REQUIRE(loaded);
    CHECK(loaded->bag.at(StackKey{kGold}) == 13);
    CHECK(loaded->bag.at(StackKey{key}) == 1);
    const auto carried = ResolveCharacter(current, nullptr, here, awards, CharacterSource::Carried);
    REQUIRE(carried);
    CHECK(carried->bag == current.bag);
    CHECK(carried->receivedThrough == 3);
    const auto fresh = ResolveCharacter(current, nullptr, here, awards, CharacterSource::Joining);
    REQUIRE(fresh);
    CHECK(fresh->bag.at(StackKey{kGold}) == 30);
    CHECK(fresh->bag.at(StackKey{key}) == 1);

    WorldSave host;
    host.key = {WorldId{10}, ActionId{9}};
    host.story = here;
    host.rewards.assign(awards.begin(), awards.end());
    host.characters.push_back(*loaded);
    const auto projection = ForGuest(host, *travelled, host.key);
    CHECK(ValidSave(projection));
    CHECK(projection.rewards.empty());
    REQUIRE(projection.characters.size() == 1);
    CHECK(projection.characters.front().bag == travelled->bag);
    CHECK(projection.characters.front().receivedThrough == 0);
    CHECK(loaded->receivedThrough == 3);
    CHECK_FALSE(RewardCount(INT32_MAX, {kGold, 1}));
    CHECK_FALSE(RewardCount(0, {kGold, 0}));
    CHECK_FALSE(RewardCount(0, {{}, 1}));
}

TEST_CASE("The guest checks the chosen character and current life before accepting a private save",
          "[join][save][req:features/session:R2][req:features/session:R3]")
{
    const SaveKey key{WorldId{7}, ActionId{8}};
    const ActorLife body{SubjectId{6}, LifeId{3}};
    const GuestChoice choice{key.world, StoryId{5}, {CharacterId{9}, "Bryn", 14}, 707};
    Character selected{choice.shown.id, body, {}, choice.story, 0, true, choice.account};
    auto& sheet = selected.sheet.emplace();
    sheet.name = choice.shown.name;
    sheet.level = choice.shown.level;
    sheet.base = "base";
    for (uint8_t id = 6; id <= 26; ++id)
        sheet.values[id] = 10;
    sheet.values[32] = 300;
    sheet.values[133] = 0;
    for (const uint8_t id : {24, 25, 26, 32})
        sheet.permanent[id] = sheet.values[id];

    WorldSave save;
    save.story = choice.story;
    save = ForGuest(save, selected, key);
    REQUIRE(MatchesGuest(save, key, body, choice));
    auto& row = save.characters.front();
    SECTION("Missing player")
    {
        save.player = {};
    }
    SECTION("Two private rows")
    {
        auto extra = row;
        extra.id = CharacterId{10};
        save.characters.push_back(extra);
    }
    SECTION("A different displayed name")
    {
        row.sheet->name = "Ria";
    }
    SECTION("Another character on the same account")
    {
        save.player = row.id = CharacterId{10};
    }
    SECTION("Another account")
    {
        ++row.account;
    }
    SECTION("A previous seat")
    {
        row.body.actor = SubjectId{4};
    }
    SECTION("An earlier life")
    {
        row.body.life = LifeId{2};
    }
    SECTION("Missing native skills")
    {
        row.sheet->values.clear();
    }
    SECTION("The wrong story")
    {
        row.lastWorld = save.story = StoryId{12};
    }
    SECTION("Reload can change the displayed level and story, but still belongs to this guest")
    {
        --row.sheet->level;
        CHECK_FALSE(MatchesGuest(save, key, body, choice));
        save.key.world = WorldId{10};
        row.lastWorld = save.story = StoryId{11};
        REQUIRE(MatchesGuest(save, save.key, body, choice));
        CHECK_FALSE(MatchesGuest(save, save.key, ActorLife{body.actor, LifeId{4}}, choice));
        ++row.account;
        CHECK_FALSE(MatchesGuest(save, save.key, body, choice));
    }
    REQUIRE(ValidSave(save));
    CHECK_FALSE(MatchesGuest(save, key, body, choice));
}

TEST_CASE("Native and serial evidence must agree before the save deadline", "[join][save]")
{
    CHECK(DecideSave({false, false, true}, 42, 42) == SaveStep::Capture);
    CHECK(DecideSave({true, false, true}, 42, 42) == SaveStep::Wait);
    CHECK(DecideSave({false, true, true}, 42, 42) == SaveStep::Wait);
    CHECK(DecideSave({false, false, false}, 42, 180041) == SaveStep::Wait);
    CHECK(DecideSave({false, false, true}, 42, 180042) == SaveStep::Expire);
    CHECK(ResolveLoad(LoadResult::Pending, LoadResult::Refused) == LoadStep::Resume);
    CHECK(ResolveLoad(LoadResult::Reverting, LoadResult::Pending) == LoadStep::Ignore);
    CHECK(ResolveLoad(LoadResult::Reverting, LoadResult::Refused) == LoadStep::Stop);
    CHECK(ResolveLoad(LoadResult::Failed, LoadResult::Loaded) == LoadStep::Ignore);
}

TEST_CASE("Give the same key only to those who lack it and refuse an overflowing gift for everyone", "[rewards]")
{
    const PlayerId a{1}, b{2};
    const std::array holdings{Holding{a, INT32_MAX}, Holding{b, 0}};
    const ItemId key{12};
    CHECK_FALSE(DecideReward({key, 1}, holdings));
    const auto credits = DecideReward({key, 1, true}, holdings);
    REQUIRE(credits);
    CHECK(*credits == std::vector<Holding>{{a, 0}, {b, 1}});
}

TEST_CASE("A carried player shares the host's arrival position without inheriting a different character's graph",
          "[join][load][req:features/session:R2]")
{
    const Character host{
        CharacterId{1}, {SubjectId{2}, LifeId{1}}, {}, {}, 0, true, 100, CharacterSheet{.name = "A", .base = "a"}};
    const PlayerId peer{2};
    Character guest{CharacterId{3}, {SubjectId{4}, LifeId{1}}};
    guest.position = Location{SubjectId{6}, 55};
    WorldSave saved;
    saved.key = {WorldId{4}, ActionId{3}};
    saved.story = StoryId{7};
    saved.player = host.id;
    saved.characters.push_back(host);
    saved.motion.push_back({{host.body, {}, 100, {SubjectId{9}, 320}}});
    saved.graphs.push_back({{{guest.body, 2}, 5, 3}, 100, 5, "OtherIdle"});
    const auto following = FollowHost(&saved, host, {{peer, guest}}, StoryId{8});
    REQUIRE(following);
    const auto image = ForGuest(saved, following->at(peer), {WorldId{8}, ActionId{1}});
    REQUIRE(image.characters.size() == 1);
    CHECK(image.characters.front().body == guest.body);
    CHECK_FALSE(image.characters.front().position); // Keep the player's place from Skyrim's loaded ESS.
    CHECK(image.motion.empty());
    CHECK(image.graphs.empty());
}

TEST_CASE("Admission requires the installed image, and terminal replies cannot restart a transfer", "[join][save]")
{
    const WorldId world{4};
    const SaveKey key{world, ActionId{6}};
    const std::string digest(32, 'a');
    const EntryStatus initial{{world, {}}};
    const EntryStatus start{key, EntryPhase::Transfer, digest};
    const EntryStatus missingBase{key, EntryPhase::MissingBase, digest};
    const EntryStatus installed{key, EntryPhase::Installed, digest};
    const EntryStatus ready{key, EntryPhase::Ready, digest};
    const EntryStatus failed{key, EntryPhase::Failed};
    const EntryStatus refused{key, EntryPhase::Refused};
    const EntryStatus timeout{key, EntryPhase::TimedOut};
    CHECK(DecideEntry(world, initial, start) == EntryStep::Advance);
    CHECK(DecideEntry(world, start, ready) == EntryStep::Ignore);
    CHECK(DecideEntry(world, start, timeout) == EntryStep::Discard);
    CHECK(DecideEntry(world, installed, ready) == EntryStep::Advance);
    CHECK(DecideEntry(world, ready, timeout) == EntryStep::Ignore);
    CHECK(DecideEntry(world, timeout, start) == EntryStep::Ignore);

    using enum VisitPath;
    const ReplyDecision ignore{ReplyStep::Ignore};
    CHECK(DecideReply({key}, AwaitingWorld, 0, 15, false, initial) == ReplyDecision{ReplyStep::BeginTransfer});
    CHECK(DecideReply({key}, Following, 0, 15, false, initial) == ignore);
    for (const auto& rejection : {failed, refused})
    {
        CHECK(DecideReply(rejection, AwaitingWorld, 0, 0, false, initial) ==
              ReplyDecision{ReplyStep::BeginTransfer, rejection.phase});
        CHECK(DecideReply(start, Joining, 0, 15, false, rejection) == ReplyDecision{ReplyStep::Reject, rejection.phase});
    }

    for (const auto& reply : {start, missingBase, installed})
    {
        CHECK(DecideReply(start, Joining, 14, 15, true, reply) == ignore);
        CHECK(DecideReply(start, AwaitingWorld, 15, 15, true, reply) == ignore);
        CHECK(DecideReply(start, Joining, 15, 15, true, {key, reply.phase, "other"}) == ignore);
    }
    CHECK(DecideReply(start, Following, 0, 0, true, missingBase) == ignore);
    CHECK(DecideReply(start, Following, 15, 15, true, missingBase) == ReplyDecision{ReplyStep::RetryFull});
    CHECK(DecideReply(start, Following, 15, 15, false, missingBase) == ignore);
    CHECK(DecideReply(start, Joining, 15, 15, false, start) == ReplyDecision{ReplyStep::Loading});
    CHECK(DecideReply(start, Joining, 15, 15, false, installed) == ReplyDecision{ReplyStep::Admit});

    CHECK(DecideReply(start, Joining, 15, 15, true, {{world, ActionId{5}}, EntryPhase::Installed, digest}) == ignore);
    CHECK(DecideReply(start, Joining, 15, 15, true, {{WorldId{3}, key.action}, EntryPhase::Failed}) == ignore);
    CHECK(DecideReply({key, EntryPhase::Transfer, "short"}, Joining, 15, 15, false,
                      {key, EntryPhase::Installed, "short"}) == ignore);
    CHECK(DecideReply(start, Following, 15, 15, true, ready) == ignore);
    CHECK(DecideReply(start, Following, 15, 15, true, timeout) == ignore);
    CHECK(DecideReply(ready, Following, 15, 15, true, installed) == ignore);
}

TEST_CASE("Only a prepared load repeats its transfer acknowledgement", "[join][load]")
{
    constexpr auto transfer = EntryPhase::Transfer;
    CHECK_FALSE(ReportLoading(transfer, LoadResult::Pending, {}, 50));
    CHECK(ReportLoading(transfer, LoadResult::Reverting, {}, 50));
    CHECK_FALSE(ReportLoading(transfer, LoadResult::Reverting, 50, 49));
    CHECK_FALSE(ReportLoading(transfer, LoadResult::Reverting, 50, 30049));
    CHECK(ReportLoading(transfer, LoadResult::Reverting, 50, 30050));
    CHECK(ReportLoading(transfer, LoadResult::Loaded, {}, 50));
    CHECK_FALSE(ReportLoading(transfer, LoadResult::Loaded, 50, 30050));
    CHECK_FALSE(ReportLoading(transfer, LoadResult::Failed, 50, 30050));
    CHECK_FALSE(ReportLoading(EntryPhase::Installed, LoadResult::Loaded, {}, 50));
}

TEST_CASE("A destination may replace only its own account's sheet and rejects invalid native values",
          "[join][records][knowledge]")
{
    Character current{CharacterId{11}, {SubjectId{5}, LifeId{1}}};
    current.lastWorld = StoryId{2};
    current.account = 31;
    auto& sheet = current.sheet.emplace();
    sheet.name = "Orin";
    sheet.base = "portable base";
    REQUIRE(ValidCharacter(current));
    auto saved = current;
    saved.sheet->level = 12;
    const auto preview = ResolveCharacter(current, &saved, StoryId{2}, {}, CharacterSource::Joining);
    REQUIRE(preview);
    CHECK(preview->sheet->level == 12);
    saved.account = 32;
    CHECK_FALSE(ResolveCharacter(current, &saved, StoryId{2}, {}, CharacterSource::Joining));

    SECTION("Unowned sheet")
    {
        current.account = 0;
    }
    SECTION("Missing sheet")
    {
        current.sheet.reset();
    }
    SECTION("A temporary form in place of a spell")
    {
        sheet.spells.push_back(0xff000800);
    }
    SECTION("A non-finite skill")
    {
        sheet.skills[2].experience = std::numeric_limits<float>::infinity();
    }
    SECTION("An invalid actor value")
    {
        sheet.values[201] = 1;
    }
    SECTION("An expired effect")
    {
        sheet.personal.effects.push_back({31, 0, 1, 1});
    }
    SECTION("An invalid key")
    {
        sheet.personal.favorites.push_back({StackKey{kGold}, 8});
    }
    SECTION("A world global")
    {
        sheet.personal.globals.emplace(101, "unrelated");
    }
    CHECK_FALSE(ValidCharacter(current));
}

TEST_CASE("A reusable save must supply the host's bound stacks before any post-load changes", "[join][load]")
{
    StackKey bound{ItemId{123}};
    bound.quest = true;
    auto worn = bound;
    worn.worn = true;
    const Bag current{{StackKey{ItemId{456}}, 20}, {worn, 1}};
    const Bag questItems{{bound, 1}};
    CHECK(WorldBindings(current) == questItems);

    WorldSave saved;
    saved.player = CharacterId{2};
    saved.characters.push_back({CharacterId{1}, {}, questItems});
    CHECK_FALSE(WorldBindings(current, &saved));
    saved.characters.push_back({saved.player});
    CHECK(WorldBindings(current, &saved) == Bag{});
    saved.characters.back().bag = current;
    CHECK(WorldBindings({}, &saved) == questItems);
    // A solo container change can restore the archived amount before the first read.
    CHECK_FALSE(WorldBindings(current, &saved, true));
    CHECK_FALSE(WorldBindings({}, nullptr, true));
}

TEST_CASE("Following a loaded host preserves the connected body and reads only the right account", "[join][load]")
{
    const PlayerId peer{2};
    const Character local{
        CharacterId{10}, {SubjectId{5}, LifeId{7}}, {}, {}, 0, true, 100, CharacterSheet{.name = "A", .base = "a"}};
    const Character guest{
        CharacterId{11}, {SubjectId{6}, LifeId{2}}, {}, {}, 0, true, 101, CharacterSheet{.name = "B", .base = "b"}};
    const CharacterRoster party{{peer, guest}};
    WorldSave saved;
    saved.key = {WorldId{5}, ActionId{8}};
    saved.story = StoryId{9};
    saved.player = local.id;
    saved.rewards = {{kGold, 10}};
    saved.characters = {local};
    auto carried = FollowHost(&saved, local, party, StoryId{20});
    REQUIRE(carried);
    CHECK(carried->at(peer).bag.empty());
    CHECK(carried->at(peer).receivedThrough == 1);
    saved.characters.push_back(guest);
    auto& earlier = saved.characters.back();
    earlier.body = {SubjectId{33}, LifeId{8}};
    earlier.bag[StackKey{kGold}] = 5;
    auto restored = FollowHost(&saved, local, party, StoryId{20});
    REQUIRE(restored);
    CHECK(restored->at(peer).body == guest.body);
    CHECK(restored->at(peer).bag.at(StackKey{kGold}) == 15);
    earlier.account = 999;
    const auto rejected = FollowHost(&saved, local, party, StoryId{20});
    REQUIRE(rejected);
    CHECK(rejected->empty());
    saved.player = guest.id;
    CHECK_FALSE(FollowHost(&saved, local, {}, StoryId{20}));
    saved.player = CharacterId{555};
    CHECK_FALSE(ValidSave(saved));
}

TEST_CASE("A carried guest cannot bring a quest outfit into the retained roster", "[join][load][equipment]")
{
    StackKey bound{ItemId{10}};
    bound.quest = true;
    auto worn = bound;
    worn.worn = true;
    auto foreign = bound;
    foreign.base = ItemId{11};
    const Character local{CharacterId{1}, {SubjectId{1}, LifeId{1}}, {{bound, 1}}, {}, 0, true, 100,
                          CharacterSheet{.name = "A", .base = "a"}};
    const Character guest{CharacterId{2}, {SubjectId{2}, LifeId{1}}, {{worn, 1}, {foreign, 1}}};
    const PlayerId player{2};
    const auto retained = FollowHost(nullptr, local, {{player, guest}}, StoryId{20});
    REQUIRE(retained);
    CHECK(retained->at(player).bag == local.bag);
}

TEST_CASE("Only the named local player can keep an identity from the loaded world",
          "[join][records][req:features/session:R2]")
{
    constexpr uint64_t account = 707;
    WorldSave save;
    save.key = {WorldId{82}, ActionId{13}};
    save.story = StoryId{91};
    save.player = CharacterId{4};
    save.characters = {
        {CharacterId{3}, {SubjectId{8}, LifeId{1}}, {}, {}, 0, true, account, CharacterSheet{.name = "A", .base = "a"}},
        {save.player, {SubjectId{9}, LifeId{1}}, {}, {}, 0, true, account, CharacterSheet{.name = "B", .base = "b"}}};

    CHECK_FALSE(OwnsTraveler(0, {}));
    CHECK(OwnsTraveler(account, save.characters.back()));
    for (const auto use : {TravelerUse::Host, TravelerUse::Import})
    {
        const auto kept = DecideTraveler(use, account, &save);
        REQUIRE(kept);
        CHECK(kept->id == save.player);
        CHECK(kept->story == save.story);
        CHECK_FALSE(kept->newStory);
        CHECK_FALSE(DecideTraveler(use, 0, &save));
        const auto fresh = DecideTraveler(use, account, nullptr);
        REQUIRE(fresh);
        CHECK(fresh->id == CharacterId{});
        CHECK(fresh->story == StoryId{});
        CHECK(fresh->newStory == (use == TravelerUse::Import));
    }

    // Another row for this account is no proof that the character at the keyboard belongs to it.
    save.characters.back().account = 909;
    CHECK_FALSE(OwnsTraveler(account, save.characters.back()));
    CHECK_FALSE(DecideTraveler(TravelerUse::Host, account, &save));
    const auto imported = DecideTraveler(TravelerUse::Import, account, &save);
    REQUIRE(imported);
    CHECK(imported->id == CharacterId{});
    CHECK(imported->story == StoryId{});
    CHECK(imported->newStory);
}

TEST_CASE("A save without a named player differs from one missing the named player record",
          "[join][records][req:features/session:R2]")
{
    WorldSave save;
    save.key = {WorldId{2}, ActionId{3}};
    save.story = StoryId{4};
    const auto host = DecideTraveler(TravelerUse::Host, 707, &save);
    REQUIRE(host);
    CHECK(host->id == CharacterId{});
    CHECK(host->story == save.story);
    CHECK_FALSE(host->newStory);
    const auto guest = DecideTraveler(TravelerUse::Import, 707, &save);
    REQUIRE(guest);
    CHECK(guest->id == CharacterId{});
    CHECK(guest->story == StoryId{});
    CHECK(guest->newStory);

    save.player = CharacterId{5};
    CHECK_FALSE(DecideTraveler(TravelerUse::Host, 707, &save));
    const auto imported = DecideTraveler(TravelerUse::Import, 707, &save);
    REQUIRE(imported);
    CHECK(imported->id == CharacterId{});
    CHECK(imported->story == StoryId{});
    CHECK(imported->newStory);
}

TEST_CASE("A rewind follows a saved character across seats and never borrows the current seat's old occupant",
          "[join][load][movement][req:features/session:R2]")
{
    const Character host{
        CharacterId{10}, {SubjectId{1}, LifeId{1}}, {}, {}, 0, true, 100, CharacterSheet{.name = "A", .base = "a"}};
    const Character current{CharacterId{11}, {SubjectId{2}, LifeId{1}}};
    Character earlier = current;
    earlier.body = {SubjectId{3}, LifeId{8}};
    earlier.position = Location{SubjectId{9}, 75};
    Character other{CharacterId{12}, current.body};
    other.position = Location{SubjectId{9}, 900};
    WorldSave saved;
    saved.key = {WorldId{4}, ActionId{3}};
    saved.story = StoryId{7};
    saved.player = host.id;
    saved.characters = {host, other, earlier};
    saved.motion.push_back({{other.body, {}, 100, *other.position}});
    saved.graphs.push_back({{{other.body, 2}, 5, 3}, 100, 5, "OtherIdle"});
    const PlayerId peer{2};
    const Character missingGuest{CharacterId{13}, earlier.body};
    const CharacterRoster connected{{peer, current}, {PlayerId{3}, missingGuest}};
    const auto following = FollowHost(&saved, host, connected, StoryId{8});
    REQUIRE(following);
    const auto& selected = following->at(peer);
    CHECK(selected.body == current.body);
    CHECK(selected.position == earlier.position);
    CHECK_FALSE(following->at(PlayerId{3}).position);
    const auto image = ForGuest(saved, selected, {WorldId{8}, ActionId{1}});
    REQUIRE(image.characters.size() == 1);
    CHECK(image.characters.front().position == earlier.position);
    CHECK(image.characters.front().body == current.body);
    CHECK(image.graphs.empty());

    // A real conflict with the live host's seat rejects only the conflicting guest.
    auto duplicate = current;
    duplicate.body = host.body;
    const auto conflicted = FollowHost(&saved, host, {{peer, duplicate}, {PlayerId{3}, missingGuest}}, StoryId{8});
    REQUIRE(conflicted);
    CHECK_FALSE(conflicted->contains(peer));
    CHECK(conflicted->contains(PlayerId{3}));

    saved.characters.pop_back();
    const auto missing = FollowHost(&saved, host, {{peer, selected}}, StoryId{8});
    REQUIRE(missing);
    CHECK_FALSE(missing->at(peer).position);
    CHECK(missing->at(peer).body == current.body);
}

TEST_CASE("A position belongs to one saved character even when an offline character shares the body",
          "[join][load][records][req:features/session:R3]")
{
    WorldSave saved;
    const ActorLife seat{SubjectId{2}, LifeId{1}};
    saved.characters = {{CharacterId{8}, seat}, {CharacterId{9}, seat}};
    GuestSample row{CharacterId{9}, 0, seat, Location{SubjectId{3}, 41}};
    REQUIRE(ApplyGuestSamples(saved, {row}));
    CHECK_FALSE(saved.characters.front().position);
    CHECK(saved.characters.back().position == row.place);
    SECTION("Another life")
    {
        row.body.life = LifeId{2};
    }
    SECTION("Another account")
    {
        row.account = 99;
    }
    SECTION("Unknown character")
    {
        row.id = CharacterId{10};
    }
    SECTION("The native host")
    {
        saved.player = row.id;
    }
    SECTION("Missing cell")
    {
        row.place->cell = {};
    }
    CHECK_FALSE(ApplyGuestSamples(saved, {row}));
}

TEST_CASE("A living guest's damage is measured below the fortified maximum of each pool",
          "[join][guest-pools][save][req:features/session:R2][req:party/each-players-own:R1]")
{
    constexpr PlayerId owner{2};
    constexpr ActorLife body{SubjectId{3}, LifeId{4}};
    ActorRecord record{owner, true, {body}};
    auto& state = record.actor.state;
    state.health = {100, 40, 120};
    state.magicka = {110, -10, 0};
    state.stamina = {120, 35, 155};
    CharacterSheet sheet;
    sheet.permanent = {{24, 100}, {25, 110}, {26, 120}};
    sheet.personal.damage = {-60, -30, -5};
    const auto read = [&] { return GuestDamage(owner, body, sheet, &record); };
    const std::array<float, 3> damage{-20, -100, 0};
    REQUIRE(read() == damage);
    CHECK_FALSE(GuestDamage(owner, body, sheet, nullptr));
    SECTION("A different owner") { record.owner = PlayerId{3}; }
    SECTION("An NPC") { record.player = false; }
    SECTION("A different actor") { record.actor.body.actor = SubjectId{5}; }
    SECTION("A retired life") { record.actor.body.life = LifeId{5}; }
    SECTION("A dead player") { state.dead = true; }
    SECTION("A lethal hit before death is confirmed") { state.health.current = 0; }
    SECTION("Unreadable health") { state.health.current = std::numeric_limits<float>::quiet_NaN(); }
    SECTION("No damage changed") { sheet.personal.damage = damage; }
    CHECK_FALSE(read());
}

TEST_CASE("A guest pool keeps its own damage when the actor reading cannot be restored on the saved sheet",
          "[join][guest-pools][save][req:features/session:R2][req:party/each-players-own:R1]")
{
    CharacterSheet sheet;
    sheet.permanent = {{24, 100}, {25, 110}, {26, 120}};
    sheet.personal.damage = {-45, -20, -10};
    constexpr ActorLife body{SubjectId{3}, LifeId{4}};
    ActorRecord record{PlayerId{2}, true, {body}};
    auto& state = record.actor.state;
    state.health = {100, 0, 55};
    state.magicka = {110, 0, 90};
    state.stamina = {120, 10, 65};
    SECTION("The actor has a different permanent health value") { state.health = {200, 0, 80}; }
    SECTION("Rounding would turn a living player into one with zero health") { state.health.current = 1e-6f; }
    SECTION("An unread pool") { state.magicka = {}; }
    SECTION("A zero maximum")
    {
        sheet.permanent[25] = 0;
        state.magicka = {};
    }
    SECTION("A negative current value") { state.magicka.current = -1; }
    SECTION("A non-finite current value") { state.magicka.current = std::numeric_limits<float>::quiet_NaN(); }
    SECTION("An overflowing maximum")
    {
        constexpr float largest = std::numeric_limits<float>::max();
        sheet.permanent[25] = largest;
        state.magicka = {largest, largest, 90};
    }
    SECTION("A positive damage modifier") { state.magicka.current = 111; }
    const PoolDamage expected{-45, -20, -65};
    CHECK(GuestDamage(record.owner, body, sheet, &record) == expected);
}

TEST_CASE("Only a matching live guest's sheet receives the pinned damage",
          "[join][guest-pools][save][req:features/session:R3][req:party/each-players-own:R1]")
{
    WorldSave saved;
    const ActorLife seat{SubjectId{2}, LifeId{1}};
    auto& guest = saved.characters.emplace_back(Character{CharacterId{9}, seat});
    guest.account = 11;
    guest.sheet.emplace().personal.damage = {-45, -12, -8};
    GuestSample sample{guest.id, guest.account, seat};
    sample.damage = std::array{0.f, -50.f, -10.f};
    REQUIRE(ApplyGuestSamples(saved, {sample}));
    CHECK(guest.sheet->personal.damage == *sample.damage);
    sample.damage = std::array{-1.f, -2.f, -3.f};
    SECTION("A character sharing the seat") { sample.id = CharacterId{8}; }
    SECTION("Another account") { ++sample.account; }
    SECTION("Another life") { sample.body.life = LifeId{2}; }
    SECTION("The native host") { saved.player = guest.id; }
    SECTION("A dead guest") { guest.alive = false; }
    SECTION("A guest without a sheet") { guest.sheet.reset(); }
    SECTION("A positive damage modifier") { sample.damage->front() = 1; }
    SECTION("A non-finite damage modifier") { sample.damage->back() = std::numeric_limits<float>::infinity(); }
    const auto before = guest;
    CHECK_FALSE(ApplyGuestSamples(saved, {sample}));
    CHECK(guest == before);
}

TEST_CASE("A pinned hand moves only the matching unplaced drop",
          "[join][records][drops][drop-save][req:features/session:R3][req:features/physics:R1]")
{
    WorldSave saved;
    const ActorLife seat{SubjectId{2}, LifeId{1}};
    saved.characters = {{CharacterId{9}, seat}};
    const SubjectId id{0xff00000000000007ULL};
    saved.inventory.objects = {{id, StackKey{ItemId{17}}, true, {}, {id}, 1, DropOrigin{{42}}}};
    auto& item = saved.inventory.objects.front();
    GuestSample sample{.id = CharacterId{9}, .body = seat, .heldDrop = Pose{id, {}, 1, 10, 20, 30}};
    REQUIRE(ApplyGuestSamples(saved, {sample}));
    CHECK(item.pose == *sample.heldDrop);
    CHECK_FALSE(item.grip);

    sample.heldDrop->x = 99;
    SECTION("The object now has a native reference")
    {
        item.drop->image = 0xff000123;
    }
    SECTION("The drop was taken")
    {
        item.present = false;
    }
    SECTION("A different drop")
    {
        sample.heldDrop->object = SubjectId{0xff00000000000008ULL};
    }
    SECTION("A previous life")
    {
        sample.body.life = LifeId{2};
    }
    CHECK_FALSE(ApplyGuestSamples(saved, {sample}));
    CHECK(item.pose.x == 10);
}

TEST_CASE("A pinned clock does not need a position and only advances its matching guest once",
          "[join][records][guest-pools][own-state][req:party/each-players-own:R1][req:party/each-players-own:R6]")
{
    WorldSave saved;
    const ActorLife seat{SubjectId{2}, LifeId{1}};
    saved.player = CharacterId{7};
    for (const auto id : {saved.player, CharacterId{8}, CharacterId{9}})
    {
        auto& player = saved.characters.emplace_back(Character{id, seat});
        player.account = 11;
        player.sheet.emplace().personal.cooldowns[45] = 7;
    }
    GuestSample sample{CharacterId{9}, 11, seat, {}, 1.25f};
    if (GENERATE(false, true))
        sample.damage = std::array{-5.f, std::numeric_limits<float>::infinity(), 0.f};
    auto stale = sample;
    stale.id = CharacterId{8};
    stale.body.life = LifeId{3};
    const GuestSample local{saved.player, 11, seat, {}, 5};
    REQUIRE(ApplyGuestSamples(saved, {stale, local, sample, sample}));
    CHECK(saved.characters[0].sheet->personal.cooldowns.at(45) == 7);
    CHECK(saved.characters[1].sheet->personal.cooldowns.at(45) == 7);
    CHECK(saved.characters[2].sheet->personal.cooldowns.at(45) == 5.75f);
    CHECK(saved.characters[2].sheet->personal.damage == PoolDamage{});
    CHECK_FALSE(saved.characters[2].position);
}

TEST_CASE("An arrival needs the right cell and allows the player's native floor adjustment",
          "[join][load][movement][req:features/session:R3]")
{
    const Location target{SubjectId{3}, 41, 51, 61};
    CHECK(AtSavedPosition({target.cell, 41, 51, 71}, target));
    CHECK_FALSE(AtSavedPosition({SubjectId{4}, 41, 51, 61}, target));
    CHECK_FALSE(AtSavedPosition({target.cell, 41, 70, 61}, target));
    CHECK_FALSE(AtSavedPosition({target.cell, 41, 51, 161}, target));
}

TEST_CASE("A wiped party returns alive and a first entry gets the loaded world's missing gifts",
          "[death][join][req:features/respawn:R3][req:features/respawn:R4]")
{
    const PlayerId returning{2}, waiting{3};
    const ItemId gift{67};
    Character dead{CharacterId{40}, {SubjectId{4}, LifeId{8}}, {}, StoryId{18}, 0, false};
    Character newcomer{CharacterId{41}, {SubjectId{5}, LifeId{1}}, {}, StoryId{70}, 19, true};
    const Character host{
        CharacterId{1}, {SubjectId{1}, LifeId{1}}, {}, {}, 0, true, 100, CharacterSheet{.name = "A", .base = "a"}};
    WorldSave save;
    save.key = {WorldId{4}, ActionId{3}};
    save.story = StoryId{18};
    save.player = host.id;
    save.rewards = {{gift, 2, false}};
    save.characters = {host, dead};
    const CharacterRoster atWipe{{waiting, newcomer}};
    const CharacterRoster all{{returning, dead}, {waiting, newcomer}};
    const auto restored = FollowHost(&save, host, all, StoryId{19}, {true, &atWipe});
    REQUIRE(restored);
    CHECK(restored->at(returning).alive);
    CHECK(restored->at(waiting).alive);
    CHECK(restored->at(waiting).bag.at(StackKey{gift}) == 2);
    CHECK(restored->at(waiting).receivedThrough == 1);
    const auto ordinary = FollowHost(&save, host, {{returning, dead}}, StoryId{19});
    REQUIRE(ordinary);
    CHECK_FALSE(ordinary->at(returning).alive);
}

TEST_CASE("A waiting player gets the selected character at the host, even if the save has its own old seat",
          "[death][load][join][req:features/respawn:R4]")
{
    const PlayerId waiting{2};
    const Character host{
        CharacterId{43}, {SubjectId{1}, LifeId{2}}, {}, {}, 0, true, 100, CharacterSheet{.name = "A", .base = "a"}};
    Character earlier{CharacterId{44}, {SubjectId{2}, LifeId{1}}};
    earlier.position = Location{SubjectId{71}, 55};
    WorldSave saved;
    saved.key = {WorldId{4}, ActionId{3}};
    saved.story = StoryId{12};
    saved.player = host.id;
    saved.characters = {host, earlier};
    saved.motion.push_back({{host.body, {}, 10, {SubjectId{32}, 24}}});
    const CharacterRoster queue{{waiting, earlier}};
    const auto following = FollowHost(&saved, host, queue, StoryId{13}, {true, &queue});
    REQUIRE(following);
    const auto& selected = following->at(waiting);
    CHECK_FALSE(selected.position);
    const auto image = ForGuest(saved, selected, {WorldId{8}, ActionId{1}});
    REQUIRE(image.characters.size() == 1);
    CHECK(image.characters.front().id == earlier.id);
    CHECK_FALSE(image.characters.front().position);
    CHECK(image.motion.empty());
}
