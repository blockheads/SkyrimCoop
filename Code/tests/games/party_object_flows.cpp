#include <algorithm>
#include <fake/ActorGames.h>
#include <fake/ChestGames.h>
#include <fake/SaveGames.h>
#include <join/Images.h>
#include <party/rules/Ownership.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr ItemId journal{0x39654}, claw{0x39647};
constexpr SubjectId arvel{0x39655};
constexpr uint32_t ms13 = 0x39645;

StackKey Bound(ItemId aBase, uint32_t aSlot, bool aQuest = false)
{
    StackKey key{aBase};
    key.quest = aQuest;
    key.alias = AliasId(ms13, aSlot);
    return key;
}

void PlaceItem(FakeInventory& aGame, const StackKey& aStack, SubjectId aObject = plate)
{
    aGame.objects[aObject] = true;
    aGame.stacks[aObject] = {aStack, 1};
}

void CheckChat(Party& aParty, const std::vector<ChatLine>& aLines)
{
    CHECK(aParty.host.Tools().DrainChat() == aLines);
    CHECK(aParty.guest.Tools().DrainChat() == aLines);
}
} // namespace

TEST_CASE_METHOD(Party, "A guest finding a key is named at the take, once despite a second tap",
                 "[party-items][chat][loose][req:features/tools:R2][req:party/the-partys:R4][req:general/once:R2]")
{
    const StackKey key{ItemId{0x93b08}};
    home.keys.insert(key.base);
    home.names[key.base] = "Key to Breezehome";
    PlaceItem(home, key);
    PlaceItem(away, key);
    REQUIRE(host.Tools().DrainChat().size() == 1);
    auto finder = Dressed(second);
    guest.Actors().Report(finder);
    REQUIRE(guest.Items().PickUp(plate));
    REQUIRE(guest.Items().PickUp(plate));
    finder.looks.name = "Runa";
    guest.Actors().Report(finder);
    Tap(guest);
    Settle();
    CHECK(host.Tools().Name(ben) == "Runa");
    CHECK(away.bag.at(plainMug) == 1);
    CHECK(away.bag.at(key) == 1);
    CHECK(home.bag.at(key) == 1);
    CHECK(host.StoryRewardCount() == 1);
    CHECK(home.formReads[key.base] == 1);
    CHECK(home.nameReads[key.base] == 1);
    CHECK_FALSE(home.nameReads.contains(mug));
    CheckChat(*this, {{{}, {}, "Ria found Key to Breezehome for the party", true}});
}

TEST_CASE_METHOD(Party, "Only the confirmed quest pickup names its guest finder on both games",
                 "[party-items][chat][loose][req:features/tools:R2][req:party/the-partys:R4][req:general/once:R2]")
{
    auto item = Bound(claw, 11, true);
    item.name = "Lucan's Claw";
    home.names[claw] = "Golden Claw";
    PlaceItem(home, item);
    PlaceItem(away, item);
    REQUIRE(host.Tools().DrainChat().size() == 1);
    guest.Actors().Report(Dressed(second));
    home.refusePickup = true;
    REQUIRE(guest.Items().PickUp(plate));
    Settle();
    REQUIRE(home.pickupAttempts == 1);
    CheckChat(*this, {});

    home.refusePickup = false;
    home.unreadable = item.alias;
    REQUIRE(guest.Items().PickUp(plate));
    Settle();
    REQUIRE(home.bag.at(item) == 1);
    CHECK(away.pickups.empty());
    CHECK(home.formReads.empty());
    CheckChat(*this, {});
    home.unreadable = {};
    host.Items().Appeared(world, plate);
    Settle();
    CHECK(home.pickupAttempts == 2);
    CHECK(away.bag.at(item) == 1);
    CHECK(host.StoryRewardCount() == 0);
    CheckChat(*this, {{{}, {}, "Ria found Lucan's Claw for the party", true}});
}

TEST_CASE_METHOD(ActorGames, "Two quest finds confirmed together keep both finders without a container menu",
                 "[party-items][chat][loose][req:features/tools:R2][req:party/the-partys:R4][req:general/once:R2]")
{
    const auto golden = Bound(claw, 11, true);
    const auto book = Bound(journal, 16);
    homeBag.names[claw] = "Golden Claw";
    homeBag.names[journal] = "Arvel's Journal";
    for (auto* bag : {&homeBag, &awayBag})
    {
        PlaceItem(*bag, golden);
        PlaceItem(*bag, book, cup);
    }
    auto leader = Dressed(first);
    leader.looks.name = "Lydia";
    host.Actors().Report(leader);
    auto finder = Dressed(second);
    guest.Actors().Report(finder);
    Settle();
    REQUIRE(host.Tools().DrainChat().size() == 1);
    REQUIRE(guest.Items().PickUp(plate));
    REQUIRE(host.Items().PickUp(cup));
    Step();
    REQUIRE(homeBag.pickupAttempts == 2);
    CHECK(host.Tools().DrainChat().empty());

    // The host confirms both moves before processing this frame's name change.
    finder.looks.name = "Runa";
    guest.Actors().Report(finder);
    Settle();
    CHECK(host.Tools().Name(ben) == "Runa");
    CHECK(awayBag.bag.at(golden) == 1);
    CHECK(awayBag.bag.at(book) == 1);
    CHECK(homeBag.formReads[claw] == 1);
    CHECK(homeBag.formReads[journal] == 1);
    CHECK(awayBag.formReads.empty());
    const std::vector<ChatLine> lines{{{}, {}, "Ria found Golden Claw for the party", true},
                                      {{}, {}, "Lydia found Arvel's Journal for the party", true}};
    CHECK(host.Tools().DrainChat() == lines);
    CHECK(guest.Tools().DrainChat() == lines);
}

TEST_CASE_METHOD(ChestGames, "A split key take and a quest list each say who took them, storing stays quiet",
                 "[party-items][chat][container-transfer][req:features/tools:R2][req:general/once:R2]"
                 "[req:party/the-partys:R4]")
{
    const StackKey key{ItemId{0x93b08}};
    const auto book = Bound(journal, 16);
    home.keys.insert(key.base);
    home.names[key.base] = "Key to Breezehome";
    home.names[journal] = "Arvel's Journal";
    homeHolders.objects[here.form].items[key] = 2;
    PutList(book);
    guest.Actors().Report(Dressed(second));
    OpenChest();
    REQUIRE(host.Tools().DrainChat().size() == 1);
    homeHolders.chunk = 1;
    homeHolders.duringWrite = [&] { homeHolders.reading = true; };
    guest.Holders().Use({there, HolderMove{HolderActions::Take, {key, 2}}});
    Settle();
    REQUIRE(away.bag.at(key) == 1);
    CheckChat(*this, {{{}, {}, "Ria found Key to Breezehome for the party", true}});

    homeHolders.duringWrite = {};
    homeHolders.reading = false;
    guest.Holders().Use({there, HolderMove{HolderActions::Take, {book, 1}}});
    Settle();
    CHECK(away.bag.at(key) == 2);
    CHECK(home.bag.at(key) == 1);
    CHECK(away.bag.at(book) == 1);
    CHECK(home.bag.at(book) == 1);
    CHECK(host.StoryRewardCount() == 1);
    CheckChat(*this, {{{}, {}, "Ria found Arvel's Journal for the party", true}});
    guest.Holders().Use({there, HolderMove{HolderActions::Store, {book, 1}}});
    Settle();
    CHECK(home.holders.at(book.alias) == SubjectId{here.form});
    CHECK(home.formReads[key.base] == 1);
    CHECK(home.formReads[journal] == 1);
    CheckChat(*this, {});
}

TEST_CASE_METHOD(Party, "A story gift for two gets one chat line even when one bag has to wait",
                 "[party-items][chat][script-items][req:features/tools:R2][req:party/the-partys:R4]"
                 "[req:general/once:R2]")
{
    const StackKey skooma{ItemId{0x57a7a}};
    home.names[skooma.base] = "Skooma";
    REQUIRE(host.Tools().DrainChat().size() == 1);
    const auto vm = host.ScriptInput();
    const ScriptInvocation story{vm->View(), {world}};
    NativeCall give{{"ObjectReference", "AddItem"}, 0x14, 0x57a7a};
    give.origin = RewardSource{.self = 0x14, .questFragment = true};
    const auto plan = story.Plan(give);
    REQUIRE(plan.items);
    REQUIRE(plan.items->operation == ScriptOp::Gift);
    vm->Queue(31, DelayedScript{72, plan.cause, false, {}, false, plan.items});
    const auto job = vm->Run(31, 72);
    REQUIRE(job);
    vm->CompleteItem(*job, {skooma.base, 3, {}, 0x14});
    CHECK_FALSE(vm->Run(31, 72));
    away.reader = true;
    Settle();
    REQUIRE(home.bag.at(skooma) == 3);
    CHECK_FALSE(away.bag.contains(skooma));
    CheckChat(*this, {{{}, {}, "The party received Skooma", true}});
    away.reader = false;
    guest.Items().ReadersFinished();
    Settle();
    CHECK(away.bag.at(skooma) == 3);
    CHECK(host.StoryRewardCount() == 1);
    CHECK_FALSE(host.Grant({skooma.base, INT32_MAX}));
    REQUIRE(host.Grant({kGold, 25}));
    Settle();
    CHECK(home.formReads[skooma.base] == 1);
    CheckChat(*this, {});
}

TEST_CASE_METHOD(Party, "Lucan's leveled gold reaches both bags once when the guest hands the claw in",
                 "[party-items][script-items][rewards][req:party/the-partys:R5][req:general/once:R1]")
{
    const ItemId list{0xc0405}; // MS13's reward, Fragment_17
    const auto vm = host.ScriptInput();
    const ScriptInvocation story{vm->View(), {world}};
    NativeCall give{{"ObjectReference", "AddItem"}, 0x14, static_cast<uint32_t>(list)};
    give.origin = RewardSource{.self = 0x14, .questFragment = true};
    const auto plan = story.Plan(give);
    REQUIRE(plan.items);
    const auto before = std::pair{home.bag[StackKey{kGold}], away.bag[StackKey{kGold}]};
    vm->Queue(31, DelayedScript{72, plan.cause, false, {}, false, plan.items});
    const auto job = vm->Run(31, 72);
    REQUIRE(job);
    vm->CompleteItem(*job, {list, 750, {}, 0x14, kGold});
    Settle();
    CHECK(home.bag[StackKey{kGold}] == before.first + 750);
    CHECK(away.bag[StackKey{kGold}] == before.second + 750);
    CHECK_FALSE(home.bag.contains(StackKey{list}));
    CHECK_FALSE(away.bag.contains(StackKey{list}));
}

TEST_CASE_METHOD(SaveGames, "A late guest gets the key and gift without replaying their chat on entry or load",
                 "[party-items][chat][join][load][req:features/tools:R2][req:party/the-partys:R2]"
                 "[req:general/arriving-later:R3][req:general/arriving-later:R4]")
{
    const StackKey key{ItemId{0x93b08}}, sword{ItemId{0x12eb7}};
    homeBag.keys.insert(key.base);
    homeBag.names[key.base] = "Key to Breezehome";
    homeBag.names[sword.base] = "Iron Sword";
    PlaceItem(homeBag, key);
    REQUIRE(host.Items().PickUp(plate));
    Frame(5);
    REQUIRE(host.Enter(ben, brought));
    Frame(4);
    REQUIRE(writer.saves == 1);
    REQUIRE(host.Grant({sword.base, 1}));
    Frame(5);
    CHECK(host.Tools().DrainChat() ==
          std::vector<ChatLine>{{{}, {}, host.Tools().Name(ana) + " found Key to Breezehome for the party", true},
                                {{}, {}, "The party received Iron Sword", true}});
    PickUp();
    Frame(22);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(awayBag.bag.at(key) == 1);
    CHECK(awayBag.bag.at(sword) == 1);
    CHECK(guest.Tools().DrainChat().empty());
    CHECK(host.Tools().DrainChat() ==
          std::vector<ChatLine>{{{}, {}, host.Tools().Name(ben) + " joined the party.", true}});

    const auto image = SaveNow();
    Resume(rewindWorld, image);
    Frame(28);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(host.Tools().DrainChat().empty());
    CHECK(guest.Tools().DrainChat().empty());
    REQUIRE(host.Grant({sword.base, 1}));
    Frame(6);
    CHECK(awayBag.bag.at(sword) == 2);
    const std::vector<ChatLine> received{{{}, {}, "The party received Iron Sword", true}};
    CHECK(host.Tools().DrainChat() == received);
    CHECK(guest.Tools().DrainChat() == received);
}

TEST_CASE_METHOD(SaveGames, "Arvel's Journal in the transferred save survives a different character's installation",
                 "[party-items][join][req:party/the-partys:R4]")
{
    const auto book = Bound(journal, 16);
    const auto foreign = Bound(journal, 7);
    const StackKey personal{journal};
    auto named = personal;
    named.name = "[Q] Arvel's Journal";
    homeBag.bag[book] = 1;
    homeBag.bag[personal] = 5;
    host.Items().StackChanged(journal);
    brought.bag[foreign] = 1;
    brought.bag[personal] = 2;
    brought.bag[named] = 1;

    Arrive();
    CHECK(reader.inherited.at(book) == 1);
    CHECK(awayBag.bag.at(book) == 1);
    CHECK_FALSE(awayBag.bag.contains(foreign));
    CHECK(awayBag.bag.at(personal) == 2);
    CHECK(awayBag.bag.at(named) == 1);
    CHECK(awayBag.marked.contains(book));
    CHECK_FALSE(awayBag.marked.contains(named));
    CHECK(homeBag.marked.contains(book));
    CHECK(homeBag.bag.at(personal) == 5);
    CHECK(homeBag.bag.at(book) == 1);
    CHECK(host.HostItems()->CountStack(ben, book) == 1);
    CHECK(awayBag.aliasEvents == 0);

    const auto image = SaveNow();
    Resume(rewindWorld, image);
    Frame(28);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(awayBag.bag.at(book) == 1);
    CHECK(awayBag.bag.at(personal) == 2);
    CHECK(homeBag.bag.at(book) == 1);
    CHECK(homeBag.aliasEvents == 0);
    CHECK(awayBag.aliasEvents == 0);
}

TEST_CASE_METHOD(Party, "A guest wins a bound pickup and the host gets the real reference once",
                 "[party-items][loose][req:features/items:E4][req:party/the-partys:R4]")
{
    const auto item = GENERATE(Bound(claw, 11, true), Bound(journal, 16));
    PlaceItem(home, item);
    PlaceItem(away, item);
    home.reenter = [&] { host.Items().StackChanged(item.base); };
    REQUIRE(guest.Items().PickUp(plate));
    Receive();
    REQUIRE(host.Items().PickUp(plate));
    host.UpdateAt(0);
    CHECK(home.pickups.empty());
    CHECK(authority.CountStack(ben, item) == 0);
    Settle();
    CHECK(home.pickups == std::vector{Quantity{item, 1}});
    CHECK(home.deletes == 0);
    CHECK(away.deletes == 0);
    CHECK(home.bag.at(item) == 1);
    CHECK(home.marked.contains(item));
    CHECK(away.marked.contains(item));
    CHECK(away.bag.at(item) == 1);
    CHECK(authority.CountStack(ana, item) == 1);
    CHECK(authority.CountStack(ben, item) == 1);
    CHECK_FALSE(home.objects.at(plate));
    CHECK_FALSE(away.objects.at(plate));
    CHECK_FALSE(home.bag.contains(StackKey{item.base}));
    CHECK_FALSE(away.bag.contains(StackKey{item.base}));
    CHECK(host.SavePoint());
}

TEST_CASE_METHOD(Party, "A returning source wakes an uncertain host pickup without a second native call",
                 "[party-items][loose][req:features/items:E4][req:general/once:R1]")
{
    const auto book = Bound(journal, 16);
    PlaceItem(home, book);
    PlaceItem(away, book);
    home.unreadable = book.alias;
    REQUIRE(guest.Items().PickUp(plate));
    Settle();
    REQUIRE(home.pickupAttempts == 1);
    CHECK(home.bag.at(book) == 1);
    CHECK(away.pickups.empty());
    CHECK_FALSE(host.SavePoint());

    home.unreadable = {};
    host.Items().Appeared(WorldId{1}, plate);
    host.Items().Appeared(world, cup);
    Settle();
    CHECK(away.pickups.empty());
    host.Items().Appeared(world, plate);
    Settle();
    CHECK(home.pickupAttempts == 1);
    CHECK(away.pickupAttempts == 1);
    CHECK(authority.CountStack(ana, book) == 1);
    CHECK(authority.CountStack(ben, book) == 1);
    CHECK(host.SavePoint());
}

TEST_CASE_METHOD(Party, "Refusing the real pickup leaves the quest reference available to both games",
                 "[party-items][loose][req:features/items:E17]")
{
    const auto book = Bound(journal, 16);
    PlaceItem(home, book);
    PlaceItem(away, book);
    home.refusePickup = true;
    guest.Items().PickUp(plate);
    Settle();
    CHECK(home.pickupAttempts == 1);
    CHECK(home.objects.at(plate));
    CHECK(away.objects.at(plate));
    CHECK(home.deletes + away.deletes == 0);
    CHECK(authority.CountStack(ana, book) == 0);
    CHECK(authority.CountStack(ben, book) == 0);
    REQUIRE(guest.Items().Status()->refusal);
    CHECK(guest.Items().Status()->refusal->reason == Reason::TransferFailed);
    home.refusePickup = false;
    host.Items().PickUp(plate);
    Settle();
    CHECK(home.pickupAttempts == 2);
    CHECK(home.bag.at(book) == 1);
    CHECK(away.bag.at(book) == 1);
}

TEST_CASE_METHOD(ChestGames, "A targeted take moves the exact journal and leaves personal copies alone",
                 "[container-transfer][party-items][req:party/the-partys:R4]")
{
    const auto book = Bound(journal, 16);
    const auto other = Bound(journal, 4);
    PutList(book);
    PutList(other);
    home.bag[StackKey{journal}] = 2;
    host.Items().StackChanged(journal);
    OpenChest();
    guest.Holders().Use({there, HolderMove{HolderActions::Take, {book, 1}}});
    Settle();
    CHECK(home.aliasEvents == 1);
    CHECK(away.aliasEvents == 1);
    for (const auto* bag : {&home, &away})
    {
        CHECK(bag->holders.at(book.alias) == SubjectId{0x14});
        CHECK(bag->holders.at(other.alias) == SubjectId{here.form});
    }
    CHECK(home.bag.at(book) == 1);
    CHECK(home.bag.at(StackKey{journal}) == 2);
    CHECK(away.bag.at(book) == 1);
    CHECK_FALSE(away.bag.contains(StackKey{journal}));
    CHECK(authority.CountStack(ben, other) == 0);
    CHECK(authority.CountStack(ana, book) == 1);
    CHECK(authority.CountStack(ben, book) == 1);
    REQUIRE(guest.Items().Status()->lastMove);
    CHECK(guest.Items().Status()->lastMove->finder == ben);
}

TEST_CASE_METHOD(SaveGames, "A bound pickup after capture reaches an arriving guest exactly once",
                 "[join][party-items][req:general/arriving-later:R1]")
{
    const auto book = Bound(journal, 16);
    PlaceItem(homeBag, book);
    REQUIRE(host.Enter(ben, brought));
    Frame(4);
    host.Items().PickUp(plate);
    Frame(5);
    PickUp();
    Frame(22);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(homeBag.bag.at(book) == 1);
    CHECK(awayBag.bag.at(book) == 1);
    CHECK(awayBag.deletes == 0);
    CHECK(host.HostItems()->CountStack(ben, book) == 1);
    const auto records = ReadRecords(SaveNow());
    REQUIRE(records);
    CHECK(records->rewards.empty());
}

TEST_CASE_METHOD(Party, "A personal name is no authority and a stale removal cannot delete an alias",
                 "[party-items][loose][req:features/items:R2]")
{
    StackKey personal{journal};
    personal.name = "[Q] Arvel's Journal";
    PlaceItem(home, personal);
    PlaceItem(away, personal);
    guest.Items().PickUp(plate);
    Receive();
    host.UpdateAt(0);
    PlaceItem(home, Bound(journal, 16));
    Settle();
    CHECK(away.bag.at(personal) == 1);
    CHECK(away.marked.empty());
    CHECK(home.objects.at(plate));
    CHECK(home.deletes == 0);
    CHECK(home.pickups.empty());
    CHECK(authority.CountStack(ana, personal) == 0);
}

TEST_CASE_METHOD(Party, "A bound pickup waits for the host reader and survives a delayed bag receipt",
                 "[party-items][loose][req:features/items:E8]")
{
    const auto book = Bound(journal, 16);
    PlaceItem(home, book);
    PlaceItem(away, book);
    home.reader = true;
    guest.Items().PickUp(plate);
    Settle();
    CHECK(home.pickupAttempts == 0);
    home.reader = false;
    home.reenter = [&] { home.reader = true; };
    host.Items().ReadersFinished();
    Settle();
    CHECK(home.pickupAttempts == 1);
    CHECK(away.pickupAttempts == 0);
    CHECK_FALSE(host.SavePoint());
    home.reader = false;
    host.Items().ReadersFinished();
    Settle();
    CHECK(home.pickupAttempts == 1);
    CHECK(away.pickupAttempts == 1);
    CHECK(authority.CountStack(ana, book) == 1);
    CHECK(authority.CountStack(ben, book) == 1);
    CHECK(host.SavePoint());
}

TEST_CASE_METHOD(Party, "A changed binding between approval and pickup is never moved or erased",
                 "[party-items][loose][req:features/items:E4]")
{
    const auto old = Bound(journal, 16);
    const auto replacement = Bound(journal, 9);
    PlaceItem(home, old);
    PlaceItem(away, old);
    home.beforePickup = [&] { PlaceItem(home, replacement); };
    guest.Items().PickUp(plate);
    Settle();
    CHECK(home.pickups.empty());
    CHECK(home.deletes + away.deletes == 0);
    CHECK(home.stacks.at(plate).item == replacement);
    CHECK(away.objects.at(plate));
    CHECK(authority.CountStack(ana, old) == 0);
    CHECK(authority.CountStack(ben, old) == 0);
    REQUIRE(guest.Items().Status()->refusal);
    CHECK(guest.Items().Status()->refusal->reason == Reason::TransferFailed);
}

TEST_CASE_METHOD(Party, "The finder keeps the real key and the party receives only missing keys",
                 "[party-items][loose][req:party/the-partys:R4]")
{
    const StackKey key{ItemId{0x93b08}};
    home.keys.insert(key.base);
    PlaceItem(home, key);
    PlaceItem(away, key);
    guest.Items().PickUp(plate);
    Settle();
    CHECK(home.bag.at(key) == 1);
    CHECK(away.bag.at(key) == 1);
    CHECK(away.pickups == std::vector{Quantity{key, 1}});
    CHECK(home.marked.empty());
    home.stacks[cup] = away.stacks[cup] = {key, 1};
    host.Items().PickUp(cup);
    Settle();
    CHECK(home.bag.at(key) == 2);
    CHECK(away.bag.at(key) == 1);
    CHECK(authority.CountStack(ana, key) == 2);
    CHECK(authority.CountStack(ben, key) == 1);
}

TEST_CASE_METHOD(SaveGames, "A bound key is one world item across a holder move, arrival and reload",
                 "[party-items][container-transfer][join][req:party/the-partys:R4]")
{
    const auto key = Bound(ItemId{0x93b08}, 5);
    homeBag.keys.insert(key.base);
    homeBag.holders[key.alias] = arvel;
    homeBag.bound[key.alias] = key;
    constexpr HolderMenu menu{static_cast<uint32_t>(arvel), 81};
    homeHolders.objects[menu.form].handle = menu.handle;
    awayHolders.objects[menu.form].handle = 82;
    REQUIRE(host.Enter(ben, brought));
    Frame(4);
    // The image still holds the key in the container. Only the receipt crosses the join.
    host.Holders().Use({menu});
    host.Holders().Use({menu, HolderMove{HolderActions::Take, {StackKey{key.base}, 1}}});
    Frame(5);
    CHECK(homeBag.aliasEvents == 0);
    CHECK(homeBag.holders.at(key.alias) == arvel);
    host.Holders().Use({menu, HolderMove{HolderActions::Take, {key, 1}}});
    Frame(5);
    REQUIRE(homeBag.aliasEvents == 1);
    PickUp();
    Frame(22);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(homeBag.aliasEvents == 1);
    CHECK(awayBag.aliasEvents == 1);
    CHECK(homeBag.bag.at(key) == 1);
    CHECK(awayBag.bag.at(key) == 1);
    CHECK_FALSE(awayBag.bag.contains(StackKey{key.base}));
    const auto files = SaveNow();
    const auto records = ReadRecords(files);
    REQUIRE(records);
    CHECK(records->rewards.empty());
    Resume(rewindWorld, files);
    Frame(28);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(homeBag.aliasEvents == 1);
    CHECK(awayBag.aliasEvents == 1);
    CHECK(awayBag.bag.at(key) == 1);
    CHECK(awayBag.marked.contains(key));
}

TEST_CASE_METHOD(Party, "The same quest fill survives losing the temporary pickup handle",
                 "[party-items][loose][req:features/items:E4]")
{
    const auto book = Bound(journal, 16);
    for (auto* game : {&home, &away})
    {
        game->objects[book.alias] = true;
        game->stacks[book.alias] = {book, 1};
    }
    home.reenter = [&] { home.objects.erase(book.alias); };
    away.reader = true;
    host.Items().PickUp(book.alias);
    Settle();
    CHECK(home.pickupAttempts == 1);
    CHECK(away.pickupAttempts == 0);
    CHECK(authority.CountStack(ana, book) == 1);
    away.reader = false;
    guest.Items().ReadersFinished();
    Settle();
    CHECK(away.pickupAttempts == 1);
    CHECK(authority.CountStack(ben, book) == 1);
    CHECK(away.deletes + home.deletes == 0);
    CHECK(host.SavePoint());
}

TEST_CASE_METHOD(Party, "A guest report cannot create a shared object",
                 "[party-items][ownership][req:party/the-partys:R4]")
{
    const auto book = Bound(journal, 16);
    guest.Items().Applied({book, 1});
    Settle();
    CHECK(authority.CountStack(ben, book) == 0);
    CHECK(authority.CountStack(ana, book) == 0);
    CHECK(home.bag.empty());
    CHECK(home.marked.empty());
    CHECK(home.aliasEvents == 0);
}

TEST_CASE_METHOD(SaveGames, "A picked-up key tops up a later arrival without bringing the host's other loot",
                 "[party-items][join][req:party/the-partys:R4]")
{
    const StackKey key{ItemId{0x93b08}};
    homeBag.keys.insert(key.base);
    PlaceItem(homeBag, key);
    host.Items().PickUp(plate);
    Frame(5);
    // This copy belongs to the previous world. It cannot satisfy the destination's personal key reward.
    const auto foreign = Bound(key.base, 6);
    brought.bag[foreign] = 1;
    const StackKey other{ItemId{0x2b3a0}};
    homeBag.keys.insert(other.base);
    brought.bag[other] = 1;
    Arrive();
    CHECK_FALSE(awayBag.bag.contains(foreign));
    CHECK_FALSE(awayBag.bag.contains(other));
    CHECK(awayBag.bag.at(goldStack) == 41);
    CHECK(awayBag.bag.at(StackKey{boots}) == 2);
    CHECK(awayBag.bag.at(key) == 1);
    const auto records = ReadRecords(SaveNow());
    REQUIRE(records);
    const auto guestRecord = std::ranges::find(records->characters, guestId, &Character::id);
    REQUIRE(guestRecord != records->characters.end());
    CHECK_FALSE(guestRecord->bag.contains(other));
    CHECK(guestRecord->bag.at(key) == 1);
    CHECK(awayBag.bag[StackKey{keepsake}] == 0);
    CHECK(homeBag.bag.at(key) == 1);
    CHECK(host.HostItems()->CountStack(ben, key) == 1);
}

TEST_CASE_METHOD(Party, "A late reference appearance wakes a guest by binding across differing local numbers",
                 "[party-items][loose][req:party/the-partys:R4]")
{
    const auto book = Bound(journal, 16);
    home.objects[book.alias] = true;
    home.stacks[book.alias] = {book, 1};
    host.Items().PickUp(book.alias);
    Settle();
    CHECK(away.pickupAttempts == 0);
    away.objects[book.alias] = true;
    away.stacks[book.alias] = {book, 1};
    guest.Items().Appeared(world, SubjectId{0xff012345});
    Settle();
    CHECK(away.pickupAttempts == 1);
    CHECK(authority.CountStack(ben, book) == 1);
    CHECK(away.deletes == 0);
}

TEST_CASE_METHOD(ActorGames, "A plain sword cannot displace the marked sword when its owner equips and clears it",
                 "[items-part][party-items][req:party/the-partys:R4][req:general/same-on-every-game:R4]")
{
    const auto sword = Bound(ItemId{0x12eb7}, 6);
    const StackKey plain{sword.base};
    PlaceItem(homeBag, sword);
    PlaceItem(awayBag, sword);
    REQUIRE(guest.Items().PickUp(plate));
    Settle();
    REQUIRE(awayBag.marked.contains(sword));
    awayBag.bag[plain] = 1;
    guest.Items().StackChanged(sword.base);
    Settle();
    CHECK(host.HostItems()->CountStack(ben, plain) == 1);
    CHECK(host.HostItems()->CountStack(ben, sword) == 1);
    CHECK(host.HostItems()->CountStack(ana, plain) == 0);
    auto owner = Dressed(second);
    auto worn = sword;
    worn.worn = true;
    // Both keys remain in the view at zero after their first use. Exercise both directions again.
    for (const bool equip : {true, false, true, false})
    {
        CAPTURE(equip);
        awayBag.bag[sword] = equip ? 0 : 1;
        awayBag.bag[worn] = equip ? 1 : 0;
        guest.Items().StackChanged(sword.base);
        owner.hands = {};
        if (equip)
            owner.hands.right = sword.base;
        guest.Actors().Report(owner);
        Settle();
        CHECK(home.actors.at(second.actor).hands == owner.hands);
        CHECK(host.HostItems()->CountStack(ben, equip ? worn : sword) == 1);
        CHECK(host.HostItems()->CountStack(ben, equip ? sword : worn) == 0);
        CHECK(host.HostItems()->CountItem(ben, sword.base) == 2);
        CHECK(host.HostItems()->CountStack(ben, plain) == 1);
        CHECK(host.HostItems()->CountStack(ana, sword) == 1);
        CHECK(awayBag.marked.contains(equip ? worn : sword));
        CHECK_FALSE(awayBag.marked.contains(plain));
    }
}

TEST_CASE_METHOD(Party, "Ordinary guest loot reaches the ledger without sharing or tagging it",
                 "[party-items][req:party/each-players-own:R3]")
{
    const StackKey sword{ItemId{0x12eb7}};
    PlaceItem(home, sword);
    PlaceItem(away, sword);
    REQUIRE(guest.Items().PickUp(plate));
    Settle();
    CHECK(away.bag.at(sword) == 1);
    CHECK(authority.CountStack(ben, sword) == 1);
    CHECK(authority.CountItem(ana, sword.base) == 0);
    CHECK(home.marked.empty());
    CHECK(away.marked.empty());
}

TEST_CASE_METHOD(SaveGames, "A new guest replaces a stale alias with the current claw and gets the earlier sword gift",
                 "[party-items][join][req:party/the-partys:R2][req:party/the-partys:R4]")
{
    const auto current = Bound(claw, 11, true);
    const auto stale = Bound(ItemId{0x93b08}, 7, true);
    const StackKey sword{ItemId{0x12eb7}};
    homeBag.bag[current] = 1;
    host.Items().StackChanged(claw);
    REQUIRE(host.Grant({sword.base, 1}));
    Frame(8);
    brought.bag[stale] = 1;
    Arrive();
    CHECK_FALSE(awayBag.bag.contains(stale));
    CHECK(awayBag.bag.at(current) == 1);
    CHECK(awayBag.marked.contains(current));
    CHECK(awayBag.bag.at(sword) == 1);
    CHECK_FALSE(awayBag.marked.contains(sword));
    CHECK(host.HostItems()->CountStack(ben, current) == 1);
    CHECK(host.HostItems()->CountStack(ben, sword) == 1);
    CHECK(homeBag.bag.at(sword) == 1);
}

TEST_CASE_METHOD(Party, "Guest temper and host enchant improve the same marked sword in place",
                 "[party-items][req:party/the-partys:R4][req:features/items:R2][req:features/items:E3]")
{
    const auto sword = Bound(ItemId{0x12eb7}, 4);
    const StackKey plain{sword.base};
    PlaceItem(home, sword);
    PlaceItem(away, sword);
    REQUIRE(guest.Items().PickUp(plate));
    Settle();
    REQUIRE(away.bag.at(sword) == 1);
    home.bag[plain] = 1;
    host.Items().StackChanged(sword.base);
    Settle();
    auto tempered = sword;
    tempered.health = 1.2f;
    home.reader = true;
    away.bag.erase(sword);
    away.bag[tempered] = 1;
    guest.Items().ReviewBag();
    Settle();
    CHECK(home.bag.at(sword) == 1);
    home.reader = false;
    host.Items().ReadersFinished();
    Settle();
    Settle();
    REQUIRE(home.bag.at(tempered) == 1);
    auto enchanted = tempered;
    if (GENERATE(true, false))
    {
        enchanted.name = "Winter's Edge";
        enchanted.weapon = true;
        enchanted.effects.push_back({ItemId{0x4605a}, 17.f, 0, 1, 21.f});
        enchanted.charge = 950.f;
    }
    else
        enchanted.enchantment = ItemId{0x4605a};
    enchanted.enchantCharge = 1000;
    home.bag.erase(tempered);
    home.bag[enchanted] = 1;
    host.Items().ReviewBag();
    Settle();
    Settle();
    CHECK(home.bag.at(plain) == 1);
    CHECK(home.bag.at(enchanted) == 1);
    CHECK(away.bag.at(enchanted) == 1);
    CHECK(home.marked.contains(enchanted));
    CHECK(away.marked.contains(enchanted));
    CHECK(authority.CountStack(ana, enchanted) == 1);
    CHECK(authority.CountStack(ben, enchanted) == 1);
    CHECK(home.aliasEdits == 1);
    CHECK(away.aliasEdits == 1);
    CHECK(authority.CountItem(ben, sword.base) == 1);
    CHECK(home.aliasEvents + away.aliasEvents == 0);

    // A missing guest mirror is insufficient evidence that the story consumed the original.
    away.bag.erase(enchanted);
    guest.Items().ReviewBag();
    Settle();
    CHECK(home.bag.at(enchanted) == 1);
    CHECK(authority.CountStack(ana, enchanted) == 1);
}

TEST_CASE_METHOD(Party, "An unreadable quest list is not a confirmed removal",
                 "[party-items][req:party/the-partys:R4]")
{
    const auto sword = Bound(ItemId{0x12eb7}, 4);
    PlaceItem(home, sword);
    PlaceItem(away, sword);
    REQUIRE(guest.Items().PickUp(plate));
    Settle();
    REQUIRE(away.bag.at(sword) == 1);
    home.unreadable = sword.alias;
    host.Items().ReviewBag();
    Settle();
    CHECK(home.bag.at(sword) == 1);
    CHECK(away.bag.at(sword) == 1);
    CHECK(authority.CountStack(ana, sword) == 1);
    CHECK(authority.CountStack(ben, sword) == 1);
    home.unreadable = {};
    host.Items().ReviewBag();
    Settle();
    CHECK(authority.CountStack(ana, sword) == 1);
    CHECK(authority.CountStack(ben, sword) == 1);
}

TEST_CASE_METHOD(SaveGames, "The guest applies a quest list edit made after its save image exactly once",
                 "[party-items][join][req:party/the-partys:R4][req:general/arriving-later:R1]")
{
    const auto sword = Bound(ItemId{0x12eb7}, 4);
    homeBag.bag[sword] = 1;
    host.Items().StackChanged(sword.base);
    Frame(5);
    REQUIRE(host.Enter(ben, brought));
    Frame(4);
    REQUIRE(writer.saves == 1);
    REQUIRE(writer.key == guest.Entry().key);

    const bool consumed = GENERATE(false, true);
    auto better = sword;
    better.health = 1.3f;
    homeBag.bag.erase(sword);
    if (!consumed)
        homeBag.bag[better] = 1;
    host.Items().ReviewBag();
    Frame(5);
    PickUp();
    Frame(28);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    REQUIRE(reader.inherited.at(sword) == 1);
    CHECK(awayBag.bag[sword] == 0);
    CHECK(awayBag.bag[better] == (consumed ? 0 : 1));
    CHECK(awayBag.aliasEdits == 1);
    CHECK(homeBag.aliasEdits == 0);
    CHECK(awayBag.bag[StackKey{sword.base}] == 0);
    CHECK(host.HostItems()->CountStack(ben, sword) == 0);
    CHECK(host.HostItems()->CountStack(ben, better) == (consumed ? 0 : 1));
    CHECK(awayBag.aliasEvents == 0);
}
