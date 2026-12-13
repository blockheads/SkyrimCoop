#include <catch2/catch.hpp>
#include <holders/rules/Transfer.h>
#include <inventory/rules/Alias.h>
#include <join/rules/Equipment.h>
#include <party/rules/Ownership.h>
#include <party/rules/Payment.h>
#include <vector>

using namespace Coop;

TEST_CASE("An event-filled returned drop stays personal unless another alias claims it",
          "[party-items][ownership][req:party/the-partys:R4]")
{
    const AliasFact returned{0x18965, 0, 3, 8, false};
    const AliasFact journal{0x39645, 16, 4, 0, false};
    auto quest = returned;
    quest.questObject = true;
    CHECK(SelectAlias({&returned, 1}) == SubjectId{});
    auto crafted = returned;
    crafted.event = 9;
    CHECK(SelectAlias({&crafted, 1}) == AliasId(crafted.quest, 0));
    auto created = returned;
    created.fill = 4;
    CHECK(SelectAlias({&created, 1}) == AliasId(created.quest, 0));
    CHECK(SelectAlias({&quest, 1}) == AliasId(quest.quest, 0));
    CHECK(SelectAlias({&journal, 1}) == AliasId(journal.quest, journal.slot));
    const AliasFact both[]{returned, journal};
    CHECK(SelectAlias(both) == AliasId(journal.quest, journal.slot));
    CHECK(ClassifyGrant({.item = StackKey{ItemId{42}}, .aliases = both}) == Grant::Shared);
    CHECK(AliasId(0xff012345, 3) == SubjectId{});
    CHECK(AliasId(0x100398, 0x10000) != AliasId(0x100398, 0));
    const AliasFact first[]{journal, quest}, second[]{quest, journal};
    CHECK(SelectAlias(first) == SelectAlias(second));
    CHECK(AliasId(journal.quest, 0) != AliasId(journal.quest, 1));
}

TEST_CASE("Story grants, keys and ordinary loot have distinct owners", "[party-items][ownership]")
{
    GrantFacts facts;
    facts.item = StackKey{ItemId{123}};
    facts.item.name = "[Q] A name the player chose";
    CHECK(ClassifyGrant(facts) == Grant::Personal);
    facts.key = true;
    CHECK(ClassifyGrant(facts) == Grant::MissingKey);
    facts.item.alias = AliasId(0x39645, 2);
    CHECK(ClassifyGrant(facts) == Grant::Shared);
    facts.item.alias = {};
    facts.key = false;
    facts.operation = GrantOperation::Add;
    facts.cause = GrantCause::Story;
    CHECK(ClassifyGrant(facts) == Grant::StoryGift);
    facts.operation = GrantOperation::Equip;
    CHECK(ClassifyGrant(facts) == Grant::StoryGift);
    const AliasFact drop{0x18965, 0, 3, 8};
    facts.aliases = {&drop, 1};
    CHECK(ClassifyGrant(facts) == Grant::ReturnedDrop);
    facts.aliases = {};
    facts.source = GrantSource::Holder;
    CHECK(ClassifyGrant(facts) == Grant::Personal);
    facts.source = GrantSource::World;
    facts.target = GrantTarget::Other;
    CHECK(ClassifyGrant(facts) == Grant::Personal);
}

TEST_CASE("A journal and a personal book stay distinct through arrival, payment and equipment",
          "[party-items][ownership][req:party/the-partys:R4]")
{
    const StackKey plain{ItemId{0x39654}};
    auto book = plain;
    book.alias = AliasId(0x39645, 16);
    auto worn = book;
    worn.wornLeft = true;
    const Bag world{{book, 1}, {plain, 5}};
    const Bag mine{{plain, 2}, {worn, 1}};
    CHECK(ArrivalBag(mine, world, true) == mine);
    CHECK(ArrivalBag(mine, world, false) == Bag{{plain, 2}, {book, 1}});
    CHECK(DecideEquipment(mine, world).action == EquipmentAction::Equip);
    CHECK(DecideEquipment(mine, {{plain, 7}}).action == EquipmentAction::Unavailable);
    CHECK(CountItem(world, book.base, ItemScope::Spendable) == 5);
}

TEST_CASE("A guest can rekey an existing binding, never establish one for the host", "[party-items][ownership]")
{
    StackKey book{ItemId{0x39654}};
    book.alias = AliasId(0x39645, 16);
    const Bag host{{book, 1}};
    auto worn = book;
    worn.worn = true;
    CHECK(CanReportBinding(host, {}, {worn, 1}));
    CHECK_FALSE(CanReportBinding(host, {{book, 1}}, {worn, 1}));
    CHECK_FALSE(CanReportBinding({}, {}, {book, 1}));
    StackKey protectedCopy{book.base};
    protectedCopy.quest = true;
    CHECK(CanReportBinding({}, {}, {protectedCopy, 1}));
    CHECK(CanReportBinding({}, {{book, 1}}, {book, -1}));
    auto invalid = book;
    invalid.alias = SubjectId{0xff000012};
    CHECK_FALSE(invalid.WellFormed());
}

TEST_CASE("Only a holder transition needs a native move in another game",
          "[party-items][ownership][req:features/items:E4]")
{
    StackKey book{ItemId{0x39654}};
    book.alias = AliasId(0x39645, 16);
    const HolderMove take{HolderActions::Take, {book, 1}};
    const std::vector lists{take.stack};
    CHECK(BindingFits(take, lists, {}));
    CHECK_FALSE(BindingFits(take, {}, {}));
    CHECK_FALSE(BindingFits(take, {}, lists));
    CHECK_FALSE(BindingFits(take, lists, lists));
    const HolderRead after{.handle = 88, .attempted = 1, .playerBindings = lists};
    CHECK(MovedBinding(BindingEdit(take), 88, after) == Amount{book, 1});
    CHECK_FALSE(MovedBinding(BindingEdit(take), 99, after));
}
