#include <bit>
#include <catch2/catch.hpp>
#include <holders/rules/Transfer.h>
#include <inventory/StackTypes.h>
#include <optional>
#include <party/rules/Payment.h>

namespace
{
using namespace Coop;
constexpr PlayerId host{1};
constexpr PlayerId guest{2};
const StackKey ring{ItemId{0x1CF2B}};
} // namespace

TEST_CASE("Only the first credit of a bound take from a holder is a find",
          "[party-items][chat][req:features/tools:R2][req:party/the-partys:R4]")
{
    const HolderTarget chest{};
    StackKey book{ItemId{0x39654}};
    CHECK_FALSE(CreditHolderTake({book, 1}, chest, {}, false, false).announce);
    book.alias = SubjectId{0x3964500000010};
    CHECK(CreditHolderTake({book, 1}, chest, {}, false, false).announce);
    CHECK_FALSE(CreditHolderTake({book, -1}, chest, {}, false, false).announce);
    CHECK_FALSE(CreditHolderTake({book, 1}, {}, {}, false, false).announce);
    CHECK_FALSE(CreditHolderTake({book, 1}, chest, {}, false, true).announce);
    CHECK_FALSE(CreditHolderTake({book, 1}, chest, guest, false, false).announce);
    CHECK_FALSE(CreditHolderTake({book, 1}, chest, {}, true, false).shareKey);
}

TEST_CASE("A key reaches missing players once and a trade stays out of party chat",
          "[party-items][chat][req:features/tools:R2]")
{
    const HolderTarget chest{};
    const StackKey key{ItemId{0xA7B36}};
    const auto find = CreditHolderTake({key, 2}, chest, {}, true, false);
    CHECK(find.announce);
    CHECK(find.shareKey);
    const auto rest = CreditHolderTake({key, 1}, chest, {}, true, true);
    CHECK_FALSE(rest.announce);
    CHECK_FALSE(rest.shareKey);
    CHECK_FALSE(CreditHolderTake({key, -1}, chest, {}, true, false).shareKey);
    const auto trade = CreditHolderTake({key, 1}, {}, guest, true, false);
    CHECK_FALSE(trade.announce);
    CHECK(trade.shareKey);
}

TEST_CASE("The native owner rolls world loot and death items, even before an actor has a model",
          "[container-transfer][loot][req:general/same-on-every-game:R5]")
{
    CHECK(AllowLoot(LootWorld::Home, LootOwner::Container, LootStep::Initialize));
    CHECK(AllowLoot(LootWorld::Joining, LootOwner::Container, LootStep::Initialize));
    CHECK_FALSE(AllowLoot(LootWorld::Guest, LootOwner::Container, LootStep::Initialize));
    // Actor initialization has a second job, installing the nonrandom outfit.
    CHECK(AllowLoot(LootWorld::Guest, LootOwner::Copy, LootStep::Initialize));
    for (const auto step : {LootStep::Leveled, LootStep::Death})
    {
        CHECK(AllowLoot(LootWorld::Home, LootOwner::Npc, step));
        CHECK_FALSE(AllowLoot(LootWorld::Home, LootOwner::Copy, step));
        CHECK(AllowLoot(LootWorld::Joining, LootOwner::Npc, step));
        CHECK_FALSE(AllowLoot(LootWorld::Guest, LootOwner::Npc, step));
        CHECK_FALSE(AllowLoot(LootWorld::Guest, LootOwner::Copy, step));
        CHECK(AllowLoot(LootWorld::Guest, LootOwner::Player, step));
    }
}

TEST_CASE("A living actor still blocks selection after exhausting loot checks",
          "[container-transfer][loot][req:features/items:R1]")
{
    CHECK(CanSubmitUnmatched({SubjectId{0x1800}}, false));
    CHECK(CanSubmitUnmatched({SubjectId{0xff000011}, {}, ActionId{5}}, false));
    CHECK_FALSE(CanSubmitUnmatched({SubjectId{0x1800}, LifeId{1}}, false));
    CHECK_FALSE(CanSubmitUnmatched({SubjectId{0xff000011}}, false));
    CHECK_FALSE(CanSubmitUnmatched({}, false));
    CHECK(CanSubmitUnmatched({SubjectId{0x1800}, LifeId{1}}, true));
    CHECK_FALSE(CanSubmitUnmatched({}, true));
}

TEST_CASE("An extra worn piece without an actor process still blocks a pickpocket selection",
          "[container-transfer][loot][req:features/items:E1]")
{
    auto worn = ring;
    worn.worn = true;
    const HolderRead waiting{22, {}, {{worn, 1}}, false};
    CHECK_FALSE(NextHolderEdit(waiting, {}));
    CHECK_FALSE(SameLoot(waiting.items, {}));
    CHECK(SameLoot(waiting.items, {{ring, 1}}));
    auto named = ring;
    named.name = "Band";
    CHECK_FALSE(SameLoot(waiting.items, {{named, 1}}));
}

TEST_CASE("A bound list on either side never becomes ordinary loot or hides a real surplus",
          "[loot][container-transfer][req:features/items:E4]")
{
    auto bound = ring;
    bound.alias = SubjectId{(uint64_t{0x39645} << 32) | 16};
    bound.quest = GENERATE(false, true);
    const Bag hostList{{ring, 1}, {bound, 1}};
    const Bag ordinary{{ring, 1}};
    CHECK(SameLoot(hostList, ordinary));
    CHECK(SameLoot(ordinary, hostList));
    CHECK_FALSE(NextHolderEdit({22, {}, hostList}, ordinary));
    CHECK_FALSE(NextHolderEdit({22, {}, ordinary}, hostList));
    const HolderRead extra{22, {}, {{bound, 1}, {ring, 2}}};
    REQUIRE_FALSE(SameLoot(extra.items, hostList));
    const auto edit = NextHolderEdit(extra, hostList);
    REQUIRE(edit);
    CHECK(edit->item == ring);
    CHECK(edit->delta == -1);
    CHECK(edit->before == 2);
}

TEST_CASE("Each placed holder's contents go to its own reference while a shop's chest is open", "[container-transfer]")
{
    const HolderTarget shop{{SubjectId{0x2000}}, 0x2000}, open{{SubjectId{0x3000}}, 0x3000, 7},
        took{{SubjectId{0x4000}}, 0x4000, 8};
    const HolderId rolled{SubjectId{0x5000}};
    const auto form = [&](HolderId aId, bool aRolled = false) {
        const auto answer = TakesContents(aId, {}, shop, open, took, aRolled);
        return std::pair{answer.target ? answer.target->form : 0, answer.pressed};
    };
    CHECK(form(shop.id) == std::pair{0x2000u, false});
    CHECK(form(open.id) == std::pair{0x3000u, false});
    CHECK(form(took.id) == std::pair{0x4000u, true});
    CHECK(form(rolled, true) == std::pair{0x5000u, false});
    CHECK(form(rolled) == std::pair{0u, false});
    // Its cell can have been purged since the press, and the chest has a new handle.
    CHECK(form(took.id, true) == std::pair{0x4000u, false});
}

TEST_CASE("A retained leveled list at zero contributes no loose items", "[container-transfer]")
{
    // 16059 retains the leveled list at zero. 16108 would report one.
    CHECK(StackCounts{3, 1, true}.Total() == 1);
    const StackCounts spent{3, 0, true};
    CHECK(spent.Total() == 0);
    CHECK(CountList(spent.Total(), 1, &ring).remaining == 0);
    // A null list must not run into protected copies.
    CHECK(CountList(StackCounts{4, -1}.Total(), 2, nullptr).remaining == 1);
}

TEST_CASE("Only the requested exact stack can cross, within both balances", "[container-transfer]")
{
    auto named = ring;
    named.name = "Sun";
    const HolderRead chest{31, {}, {{ring, 6}, {named, 2}}};
    const HolderMove take{HolderActions::Take, {named, 4}};
    const HolderMove put{HolderActions::Store, {named, 4}};
    const HolderAction receive{false, HolderReason::Container};
    const auto actual = PlanHolderMove(host, host, {receive, {ring, 1}}, chest, {}, std::nullopt);
    REQUIRE(actual);
    CHECK(actual->edit.player == receive);
    REQUIRE_FALSE(PlanHolderMove(guest, host, put, chest, {{ring, 8}}, std::nullopt));
    REQUIRE_FALSE(PlanHolderMove(guest, host, take, chest, {{named, INT32_MAX}}, std::nullopt));
    const auto transfer = PlanHolderMove(guest, host, take, chest, {}, std::nullopt);
    REQUIRE(transfer);
    CHECK_FALSE(transfer->edit.player);
    const auto local = PlanHolderMove(host, host, take, chest, {}, std::nullopt);
    REQUIRE(local);
    CHECK(local->edit.player == HolderActions::Take);
    CHECK(transfer->edit.before == 2);
    CHECK(transfer->edit.delta == -2);
    CHECK(transfer->carried == named);
    CHECK(ObservedMove(transfer->edit, chest, {31, {}, {{named, 1}}, false, 2}) == 1);
    CHECK(ObservedMove(transfer->edit, chest, {31, {}, {}, false, 1}) == 1);
    CHECK(ObservedMove(transfer->edit, chest, {31, {}, {}}) == 0);
    CHECK(ObservedMove(transfer->edit, chest, {32, {}, {}, false, 2}) == 0);
    CHECK(ObservedMove(transfer->edit, chest, chest) == 0);
}

TEST_CASE("An invalid move, a protected item or an unsafe unequip cannot change either holder", "[container-transfer]")
{
    HolderRead chest{31, {}, {{ring, 2}}};
    CHECK_FALSE(PlanHolderMove(guest, host, {HolderActions::Take, {ring, -1}}, chest, {}, std::nullopt));
    CHECK_FALSE(PlanHolderMove(guest, host, {HolderAction{false, std::bit_cast<HolderReason>(uint8_t{9})}, {ring, 1}},
                               chest, {}, std::nullopt));
    auto bound = ring;
    bound.quest = true;
    chest.items[bound] = 1;
    CHECK_FALSE(PlanHolderMove(guest, host, {HolderActions::Take, {bound, 1}}, chest, {}, std::nullopt));
    auto worn = ring;
    worn.wornLeft = true;
    chest.items[worn] = 1;
    const HolderMove take{HolderActions::Take, {worn, 1}};
    CHECK_FALSE(PlanHolderMove(guest, host, take, chest, {}, std::nullopt));
    chest.process = true;
    const auto plan = PlanHolderMove(guest, host, take, chest, {}, std::nullopt);
    REQUIRE(plan);
    CHECK(plan->carried == ring);
    const auto fromCopy =
        PlanHolderMove(guest, host, {HolderActions::Take, {ring, 1}}, {31, {}, {{worn, 1}}, true}, {}, std::nullopt);
    REQUIRE(fromCopy);
    CHECK(fromCopy->edit.item == worn);
    CHECK_FALSE(PlanHolderMove(guest, host, {HolderActions::Store, {worn, 1}}, chest, {{worn, 1}}, std::nullopt));
    // Unequipped but still there. Losing the worn key alone is not a removal.
    CHECK(ObservedMove(plan->edit, chest, {31, {}, {{ring, 3}}, true, 1}) == 0);
}

TEST_CASE("An actor holder needs that NPC's current life and host handle", "[container-transfer]")
{
    constexpr ActorLife npc{SubjectId{0x1822}, LifeId{4}};
    constexpr ActorSource sources[]{{npc, 0x1822, 99}};
    ActorRole role{npc, PlayerId{1}, false, false};
    const HolderId id{npc.actor, npc.life};
    REQUIRE(HostTarget(id, &role, sources));
    CHECK_FALSE(HostTarget({npc.actor, LifeId{3}}, &role, sources));
    CHECK_FALSE(HostTarget(id, &role, {}));
    CHECK_FALSE(HostTarget(id, nullptr, sources));
    role.player = true;
    CHECK_FALSE(HostTarget(id, &role, sources));
    CHECK_FALSE(HostTarget({npc.actor}, &role, sources));
    CHECK_FALSE(HostTarget({SubjectId{0xFF000011}}, nullptr, {}));
    CHECK_FALSE(HostTarget({SubjectId{0x14}}, nullptr, {}));
}

TEST_CASE("A move belongs to its live opener and current target handle", "[container-transfer]")
{
    constexpr ActorLife body{SubjectId{123}, LifeId{1}};
    constexpr HolderId chest{SubjectId{0x1800}};
    const HolderRequest take{body, chest, 1, HolderMove{HolderActions::Take, {ring, 1}}};
    const OpenHolder open{body, chest, 51};
    CHECK(CanUseHolder({body}, take));
    CHECK_FALSE(CanUseHolder({body, false}, take));
    CHECK_FALSE(CanUseHolder({body, true, true}, take));
    CHECK_FALSE(CanUseHolder({{body.actor, LifeId{2}}}, take));
    CHECK_FALSE(RequestedTarget(take, nullptr, nullptr, {}));
    const auto target = RequestedTarget(take, &open, nullptr, {});
    REQUIRE(target);
    CHECK(target->handle == 51);
    const auto store = HolderMove{HolderActions::Store, {ring, 3}};
    const auto plan = PlanHolderMove(guest, host, store, {51, {}, {{ring, INT32_MAX - 1}}}, {{ring, 2}}, std::nullopt);
    REQUIRE(plan);
    CHECK(plan->edit.delta == 1);
}

TEST_CASE("A replaced copy with the same form cannot receive its predecessor's menu press", "[container-transfer]")
{
    const HolderId id{SubjectId{0x234}, LifeId{2}};
    const ActorKey key{WorldId{7}, {id.object, id.life}, 0xff001231, 11};
    const HolderTarget original{id, key.form, 17, key};
    auto other = original;
    ++other.copy->registration;
    CHECK_FALSE(SameMenu(other, original));
    CHECK(SameMenu(original, original));
}

TEST_CASE("Gift edits distinguish an unrestricted gift from ordinary loot", "[container-transfer][gifts]")
{
    const HolderRead holder{24, {}, {{ring, 2}}};
    const HolderMove receive{HolderActions::Receive, {ring, 1}};
    auto bound = ring;
    bound.alias = SubjectId{0x123400000005};
    const HolderMove gift{HolderActions::Receive, {bound, 1}};
    for (const uint32_t filter : {0u, 0x240u})
    {
        const GiftOffer offer{7, {}, {}, filter};
        const auto plan = PlanHolderMove(guest, host, receive, holder, {}, offer);
        REQUIRE(plan);
        CHECK(plan->edit == HolderEdit{ring, 2, -1, {}, nullptr, filter});
        CHECK(BindingEdit(gift, offer) == HolderEdit{bound, 1, -1, HolderActions::Receive, &BindingFits, filter});
    }
    const auto loot = PlanHolderMove(guest, host, {HolderActions::Take, {ring, 1}}, holder, {}, std::nullopt);
    REQUIRE(loot);
    CHECK_FALSE(loot->edit.giftFilter);
    CHECK_FALSE(BindingEdit({HolderActions::Take, {bound, 1}}).giftFilter);
}

TEST_CASE("Only a complete matching host binding may take the native alias path",
          "[container-transfer][party-items][req:features/items:E4]")
{
    auto key = ring;
    key.alias = SubjectId{(uint64_t{0x39645} << 32) | 5};
    HolderRead holder{24};
    holder.bindings.push_back({key, 2});
    const HolderMove take{HolderActions::Take, {key, 2}};
    const HolderMove store{HolderActions::Store, {key, 2}};
    CHECK(CanMoveBinding(take, holder, {}));
    CHECK(CanMoveBinding({HolderActions::Steal, {key, 2}}, holder, {}));
    CHECK_FALSE(ValidContents({{SubjectId{24}}, ActionId{1}, {{key, 2}}}));
    CHECK_FALSE(CanMoveBinding({HolderActions::Take, {key, 1}}, holder, {}));
    CHECK_FALSE(CanMoveBinding(take, holder, {{key, 1}}));
    CHECK_FALSE(CanMoveBinding(store, holder, {{key, 2}}));
    CHECK_FALSE(PlanHolderMove(guest, host, store, holder, {{key, 2}}, std::nullopt));
    holder.bindings.clear();
    CHECK(CanMoveBinding(store, holder, {{key, 2}}));
    const HolderEdit edit{key, 2, -2, HolderActions::Steal};
    holder.attempted = 2;
    CHECK_FALSE(MovedBinding(edit, 24, holder));
    auto stolen = key;
    stolen.owner = ItemId{23};
    holder.playerBindings.push_back({stolen, 2});
    CHECK(MovedBinding(edit, 24, holder) == Amount{stolen, 2});
    CHECK_FALSE(MovedBinding(edit, 25, holder));
    holder.bindings.push_back({key, 2});
    CHECK_FALSE(MovedBinding(edit, 24, holder));
}

TEST_CASE("A binding receipt identifies one kind of holder and a legal removal reason",
          "[container-transfer][party-items][req:features/items:E4]")
{
    auto key = ring;
    key.alias = SubjectId{0x123400000005};
    const HolderId placed{SubjectId{0x234}};
    const HolderId actor{SubjectId{0x235}, LifeId{2}};
    const HolderId created{SubjectId{0xff001234}, {}, ActionId{7}};
    const HolderMove take{HolderActions::Take, {key, 1}};
    CHECK(ValidBinding({placed, take}));
    CHECK(ValidBinding({created, take}));
    CHECK_FALSE(ValidBinding({{created.object}, take}));
    CHECK_FALSE(ValidBinding({{actor.object, actor.life, created.birth}, take}));
    CHECK_FALSE(ValidBinding({{placed.object, {}, created.birth}, take}));
    CHECK_FALSE(ValidBinding({{SubjectId{0x14}}, take}));
    CHECK_FALSE(ValidBinding({{SubjectId{0x1ff001234}, {}, created.birth}, take}));
    auto move = take;
    move.action = HolderActions::Give;
    CHECK(ValidBinding({actor, move}));
    CHECK_FALSE(ValidBinding({placed, move}));
    move.action = {true, HolderReason::Sale};
    CHECK(ValidBinding({actor, move}));
    CHECK(ValidBinding({placed, move}));
    CHECK_FALSE(ValidBinding({created, move}));
    move.stack.item.quest = true;
    CHECK_FALSE(ValidBinding({actor, move}));
    move.action = {true, HolderReason::Steal};
    CHECK_FALSE(ValidBinding({placed, move}));
    move.action = {false, std::bit_cast<HolderReason>(uint8_t{3})};
    CHECK_FALSE(ValidBinding({placed, move}));
}

TEST_CASE("An FF container selection needs a birth and the current local handle",
          "[container-transfer][req:features/items:R1]")
{
    const ObjectId hostId{0xff004321, ActionId{123}};
    const ObjectAddress here{0xff000077, 12};
    const auto target = CreatedTarget(hostId, here);
    REQUIRE(target);
    CHECK(target->id.object == SubjectId{hostId.form});
    CHECK(target->handle == here.handle);
    CHECK(target->form == here.form);
    CHECK_FALSE(CreatedTarget({hostId.form}, here));
    CHECK_FALSE(CreatedTarget(hostId, ObjectAddress{here.form}));
    CHECK_FALSE(CreatedTarget(hostId, {}));
    CHECK_FALSE(HostTarget(target->id, nullptr, {}));
    HolderRequest open{{}, target->id, 1};
    CHECK(RequestedTarget(open, nullptr, nullptr, {}, &*target));
    open.holder.birth = ActionId{124};
    CHECK_FALSE(RequestedTarget(open, nullptr, nullptr, {}, &*target));
}

TEST_CASE("A repeated container press gets a reason even after Take All has closed the menu", "[container-transfer]")
{
    const HolderTarget chest{{SubjectId{0x1800}}, 0x1800, 51};
    const auto id = chest.id.object;
    CHECK(FromHolderMenu({id, Reason::StaleOffer, 2}, {}));
    CHECK(FromHolderMenu({id, Reason::Insufficient}, chest));
    CHECK_FALSE(FromHolderMenu({SubjectId{0x1801}, Reason::Insufficient}, chest));
    // An expired trade offer and a refused grab have their own callers.
    CHECK_FALSE(FromHolderMenu({id, Reason::StaleOffer}, chest));
    CHECK_FALSE(FromHolderMenu({id, Reason::Held, 2}, chest));
}

TEST_CASE("A script spends plain items first and keeps each eligible variant intact",
          "[script-items][req:features/items:R2]")
{
    auto named = ring;
    named.name = "Sun";
    named.enchantment = ItemId{0x123};
    auto worn = named;
    worn.wornLeft = true;
    auto quest = ring;
    quest.quest = true;
    Bag carried{{ring, 2}, {named, 3}, {worn, 1}, {quest, 1}};
    ScriptAction move{ScriptOp::Store, guest, {}, {}, ring.base, 6};
    const auto parts = PlanScriptStacks(move, carried, {});
    REQUIRE(parts == std::vector<Amount>{{ring, -2}, {named, -3}});
    CHECK(CanMoveScriptStack(move.operation, parts.back(), carried, {}));
    CHECK_FALSE(CanMoveScriptStack(move.operation, parts.back(), carried, {{named, INT32_MAX}}));
    carried.erase(named);
    carried[ring] += 7;
    CHECK_FALSE(CanMoveScriptStack(move.operation, parts.back(), carried, {}));
    move.operation = ScriptOp::Take;
    CHECK(PlanScriptStacks(move, {}, carried) == std::vector<Amount>{{ring, 6}});
    carried.erase(ring);
    CHECK(PlanScriptStacks(move, {}, carried).empty());
}

TEST_CASE("Only an unrelated ordinary chest press can pass a missing placed reference", "[container-transfer]")
{
    CHECK(RetryHolder(HolderBlock::Reader, 29999));
    CHECK_FALSE(RetryHolder(HolderBlock::Reader, 30000));
    CHECK(RetryHolder(HolderBlock::Missing, 1999));
    CHECK_FALSE(RetryHolder(HolderBlock::Missing, 2000));
    CHECK_FALSE(RetryHolder(HolderBlock::Replaced, 0));
    const ScriptAction move{.operation = ScriptOp::Store, .player = guest, .target = {SubjectId{0x1a001}}};
    HolderRequest other{.holder = {SubjectId{0x1a003}}};
    CHECK(IndependentChest(move, host, other));
    CHECK_FALSE(IndependentChest(move, guest, other));
    CHECK_FALSE(IndependentChest(move, host, {}));
    other.barter.emplace();
    CHECK_FALSE(IndependentChest(move, host, other));
    other.barter.reset();
    other.holder.life = LifeId{1};
    CHECK_FALSE(IndependentChest(move, host, other));
    other.holder = {move.target.actor};
    CHECK_FALSE(IndependentChest(move, host, other));
}

TEST_CASE("A borrowed gift list only lets the adjacent independent guest chest proceed", "[gift-menu][holders]")
{
    const ActorLife picker{SubjectId{15}, LifeId{3}}, provider{SubjectId{28}, LifeId{4}};
    const GiftOffer offer{48, picker, provider, 56, true};
    HolderRequest press{picker, {provider.actor, provider.life}, 1, HolderMove{HolderActions::Give, {ring, 1}}, {}, 48};
    CHECK(DuringGift(host, offer, host, &press, false) == GiftQueueStep::SkipSelection);
    CHECK(DuringGift(host, offer, host, &press, true) == GiftQueueStep::Stop);
    CHECK(DuringGift(host, offer, guest, &press, false) == GiftQueueStep::Stop);
    press.move.reset();
    CHECK(DuringGift(host, offer, host, &press, false) == GiftQueueStep::Stop);
    CHECK(DuringGift(host, offer, guest, nullptr, false) == GiftQueueStep::Stop);

    HolderRequest chest{.holder = {provider.actor}};
    CHECK(DuringGift(host, offer, guest, &chest, false) == GiftQueueStep::Stop);
    chest.holder = {SubjectId{0x1a003}};
    CHECK(DuringGift(host, offer, guest, &chest, false) == GiftQueueStep::ServeChest);
    CHECK(DuringGift(host, offer, host, &chest, false) == GiftQueueStep::Stop);
    chest.barter.emplace();
    CHECK(DuringGift(host, offer, guest, &chest, false) == GiftQueueStep::Stop);
    chest.barter.reset();
    chest.move = HolderMove{HolderActions::Take, {ring, 1}};
    CHECK(DuringGift(host, offer, guest, &chest, false) == GiftQueueStep::ServeChest);
    chest.move->stack.item.quest = true;
    CHECK(DuringGift(host, offer, guest, &chest, false) == GiftQueueStep::Stop);
}

TEST_CASE("A remote gift belongs to one picker, direction, provider and wait",
          "[gift-menu][req:features/dialogue:R5]")
{
    const ActorLife picker{SubjectId{15}, LifeId{3}}, provider{SubjectId{28}, LifeId{4}};
    GiftOffer offer{48, picker, provider, 56, true};
    HolderRequest request{picker, {provider.actor, provider.life}, 1,
                          HolderMove{HolderActions::Give, {ring, 1}}, {}, 48};
    CHECK(MatchesGift(request, offer));
    CHECK_FALSE(MatchesGift(request, {}));
    request.gift = 0;
    CHECK_FALSE(MatchesGift(request, offer));
    CHECK_FALSE(MatchesGift(request, {}));
    request.gift = 49;
    CHECK_FALSE(MatchesGift(request, offer));
    request.gift = 48;
    request.move->action = HolderActions::Receive;
    CHECK_FALSE(MatchesGift(request, offer));
    request.move->action = HolderActions::Give;
    request.move->stack.item.owner = ItemId{31};
    CHECK_FALSE(MatchesGift(request, offer));
    offer.showStolen = true;
    CHECK(MatchesGift(request, offer));
    request.move->stack.item.quest = true;
    CHECK_FALSE(MatchesGift(request, offer));
    request.move.reset();
    CHECK(MatchesGift(request, offer));
    request.holder.life = LifeId{5};
    CHECK_FALSE(MatchesGift(request, offer));
    request.holder.life = provider.life;
    request.actor = provider;
    CHECK_FALSE(MatchesGift(request, offer));
    CHECK(AddGiftValue(7, 12, -3) == 43);
    CHECK(AddGiftValue(42, 0, 1) == 42);
    CHECK(AddGiftValue(13, 100000, INT32_MAX) == INT32_MAX);
}

TEST_CASE("A delayed GiftMenu may open once and can stay visible as long as the player likes",
          "[gift-menu][req:features/dialogue:R5]")
{
    GiftWindow menu{{.giving = true}, GiftStep::Preparing, 20};
    CHECK(NextGiftStep(menu, GiftReady::Missing, false, 2019) == GiftAction::Wait);
    CHECK(NextGiftStep(menu, GiftReady::Missing, false, 2020) == GiftAction::Finish);
    CHECK(NextGiftStep(menu, GiftReady::Copy, false, 45) == GiftAction::Open);
    menu.step = GiftStep::Opening;
    CHECK(NextGiftStep(menu, GiftReady::Copy, false, 46) == GiftAction::Wait);
    CHECK(NextGiftStep(menu, GiftReady::Copy, true, 47) == GiftAction::Showing);
    CHECK(NextGiftStep(menu, GiftReady::Copy, false, 2020) == GiftAction::Hide);
    menu.offer.cancelled = true;
    CHECK(NextGiftStep(menu, GiftReady::Copy, false, 47) == GiftAction::Hide);
    menu.offer.cancelled = false;
    menu.step = GiftStep::Open;
    CHECK(NextGiftStep(menu, GiftReady::Copy, true, 150000) == GiftAction::Showing);
    CHECK(NextGiftStep(menu, GiftReady::Missing, true, 150000) == GiftAction::Hide);
    CHECK(NextGiftStep(menu, GiftReady::Copy, false, 150000) == GiftAction::Drain);
}

TEST_CASE("A gift keeps its ticket until the movie closes and the guest drains the last press",
          "[gift-menu][req:features/dialogue:R5][req:party/each-players-own:R8]")
{
    GiftWindow menu{{.giving = true}, GiftStep::Open, 20};
    CHECK(NextGiftStep(menu, GiftReady::Copy, false, 30) == GiftAction::Drain);
    CHECK(NextGiftStep(menu, GiftReady::Missing, false, 30) == GiftAction::Drain);
    menu.offer.cancelled = true;
    CHECK(NextGiftStep(menu, GiftReady::Copy, true, 30) == GiftAction::Hide);
    menu.step = GiftStep::Hiding;
    CHECK(NextGiftStep(menu, GiftReady::Missing, true, 3000) == GiftAction::Wait);
    CHECK(NextGiftStep(menu, GiftReady::Missing, false, 3000) == GiftAction::Drain);
    menu.step = GiftStep::Draining;
    CHECK(NextGiftStep(menu, GiftReady::Missing, false, 3000) == GiftAction::Finish);
    menu.offer.cancelled = false;
    CHECK(NextGiftStep(menu, GiftReady::Copy, false, 3000) == GiftAction::Finish);
}

TEST_CASE("Only the requested opening confirms the stock sent to this viewer",
          "[gift-menu][container-transfer][req:features/dialogue:R5][req:features/items:R1]")
{
    const HolderOpened reply{12, ActionId{31}};
    CHECK(AnswersList(12, reply, ActionId{31}));
    CHECK(AnswersList(12, reply, ActionId{32}));
    CHECK_FALSE(AnswersList(12, reply, ActionId{30}));
    CHECK_FALSE(AnswersList(13, reply, ActionId{31}));
    CHECK_FALSE(AnswersList(0, reply, ActionId{31}));
    CHECK_FALSE(AnswersList(0, {0, ActionId{31}}, ActionId{31}));
    CHECK_FALSE(AnswersList(12, {12, {}}, ActionId{31}));
}

TEST_CASE("A guest can choose an NPC gift only from a fresh host list", "[gift-menu][req:features/dialogue:R5]")
{
    GiftWindow menu{{}, GiftStep::Preparing, 20};
    CHECK(NextGiftStep(menu, GiftReady::Copy, true, 60) == GiftAction::Wait);
    CHECK(NextGiftStep(menu, GiftReady::Copy, false, 60) == GiftAction::ReadStock);
    CHECK(NextGiftStep(menu, GiftReady::Busy, false, 40000) == GiftAction::WaitForMenu);
    CHECK(NextGiftStep(menu, GiftReady::Reading, false, 2120) == GiftAction::Wait);
    CHECK(NextGiftStep(menu, GiftReady::Stock, false, 2120) == GiftAction::Open);
    CHECK(NextGiftStep(menu, GiftReady::Reading, false, 30019) == GiftAction::Wait);
    CHECK(NextGiftStep(menu, GiftReady::Reading, false, 30020) == GiftAction::Finish);
    menu.step = GiftStep::StockRefused;
    CHECK(NextGiftStep(menu, GiftReady::Stock, false, 100) == GiftAction::Finish);
    menu.step = GiftStep::Preparing;
    menu.offer.cancelled = true;
    CHECK(NextGiftStep(menu, GiftReady::Busy, false, 100) == GiftAction::Finish);
    CHECK(NextGiftStep(menu, GiftReady::Stock, true, 100) == GiftAction::Finish);
}

TEST_CASE("A gift provider must be the original living NPC", "[gift-menu][req:features/dialogue:R5]")
{
    constexpr ActorLife provider{SubjectId{27}, LifeId{3}};
    CopyView view;
    CHECK_FALSE(view.LivingNpc(provider));
    auto& record = view.actors[provider.actor].record;
    record.actor.body = provider;
    CHECK(view.LivingNpc(provider));
    record.actor.state.dead = true;
    CHECK_FALSE(view.LivingNpc(provider));
    record.actor.state.dead = false;
    record.actor.body.life = LifeId{4};
    CHECK_FALSE(view.LivingNpc(provider));
}

TEST_CASE("Advancing a planned transfer tracks partial stores, gifts, late refusals and the 32-write bound",
          "[container-transfer][gift-menu]")
{
    const HolderRead before{31, {}, {{ring, 2}}};
    const auto planned = PlanHolderMove(guest, host, {HolderActions::Give, {ring, 4}}, before, {{ring, 4}},
                                        GiftOffer{7, {}, {}, 0u, true});
    REQUIRE(planned);
    CHECK(AdvanceTransfer(*planned, before, std::nullopt).step == TransferStep::Wait);
    CHECK(AdvanceTransfer(*planned, before, before).step == TransferStep::Refuse);

    const HolderRead storedTwo{.handle = 31, .items = {{ring, 4}}, .attempted = 2, .giftUnit = 15};
    const auto part = AdvanceTransfer(*planned, before, storedTwo);
    CHECK(part.step == TransferStep::Change);
    CHECK(part.moved == -2);
    CHECK(part.giftValue == 30);
    CHECK(part.edit.delta == 2);

    const auto paused = AdvanceTransfer(part, storedTwo, std::nullopt);
    CHECK(paused.step == TransferStep::Partial);
    CHECK(paused.moved == -2);
    CHECK(paused.edit.delta == 2);
    const auto stopped =
        AdvanceTransfer(part, storedTwo, HolderRead{.handle = 31, .items = {{ring, 4}}, .giftUnit = 99});
    CHECK(stopped.step == TransferStep::Done);
    CHECK(stopped.giftValue == 30);

    const HolderRead stock{31, {}, {{ring, 3}}};
    const HolderTransfer at31{.edit = {ring, 3, -3}, .carried = ring, .moved = 31, .writes = 31u};
    const auto yielded = AdvanceTransfer(at31, stock, HolderRead{31, {}, {{ring, 2}}, false, 1});
    CHECK(yielded.step == TransferStep::Partial);
    CHECK(yielded.moved == 32);
    CHECK(yielded.edit.delta == -2);
    const auto finished = AdvanceTransfer(at31, stock, HolderRead{31, {}, {}, false, 3});
    CHECK(finished.step == TransferStep::Done);
    CHECK(finished.moved == 34);
}

TEST_CASE("A closed chest takes the result of this game's own press",
          "[container-transfer][req:features/items:R1]")
{
    const CopyView view;
    const HolderTarget open{{SubjectId{0xC2CE4}}, 0xC2CE4, 40};
    const HolderTarget took{{SubjectId{0xC2CE8}}, 0xC2CE8, 41};
    CHECK(ShowContents(open.id, open, view, {}));
    CHECK_FALSE(ShowContents(took.id, open, view, {}));
    // Take All closes the menu before the host's result arrives.
    CHECK(ShowContents(took.id, std::nullopt, view, took));
    CHECK(ShowContents(took.id, open, view, took));
    CHECK_FALSE(ShowContents(open.id, std::nullopt, view, took));
}

TEST_CASE("Only the host's own roll of a placed container is published to every game",
          "[container-transfer][req:features/items:E1]")
{
    // A placed barrel is rolled on the host only.
    CHECK(PublishRoll(LootWorld::Home, LootOwner::Container, LootStep::Initialize));
    // A guest never rolls one (AllowLoot); joining is still the solo world.
    CHECK_FALSE(PublishRoll(LootWorld::Guest, LootOwner::Container, LootStep::Initialize));
    CHECK_FALSE(PublishRoll(LootWorld::Joining, LootOwner::Container, LootStep::Initialize));
    // An NPC's inventory, the leveled step inside a roll and death items travel their own ways.
    for (const auto owner : {LootOwner::Npc, LootOwner::Player, LootOwner::Copy})
        CHECK_FALSE(PublishRoll(LootWorld::Home, owner, LootStep::Initialize));
    CHECK_FALSE(PublishRoll(LootWorld::Home, LootOwner::Container, LootStep::Leveled));
    CHECK_FALSE(PublishRoll(LootWorld::Home, LootOwner::Container, LootStep::Death));
}
