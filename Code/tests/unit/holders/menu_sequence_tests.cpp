#include <catch2/catch.hpp>
#include <holders/rules/Menu.h>
#include <holders/rules/Stock.h>

namespace
{
using namespace Coop;
constexpr ActorLife customer{SubjectId{3}, LifeId{2}};
constexpr HolderId chest{SubjectId{5}};
const StackKey key{ItemId{7}};
} // namespace

TEST_CASE("A late party gift belongs to its own provider even after leaving", "[holders][gift]")
{
    SelectionFacts read{.toPlayer = true,
                        .reason = HolderReason::Container,
                        .actor = true,
                        .giftOpen = true,
                        .handle = 17,
                        .provider = 17};
    CHECK(SelectTransfer(read) == SelectionStep::Consume);
    read.playing = true;
    CHECK(SelectTransfer(read) == SelectionStep::Gift);
    read.nativeWaiting = true;
    CHECK(SelectTransfer(read) == SelectionStep::Native);
    read.nativeWaiting = false;
    read.provider = 18;
    CHECK(SelectTransfer(read) == SelectionStep::Native);
    read.giftOpen = false;
    read.containerOpen = true;
    read.menu = 17;
    CHECK(SelectTransfer(read) == SelectionStep::Post);
    read.handle.reset();
    CHECK(SelectTransfer(read) == SelectionStep::ReadHandle);
    read.moving = true;
    CHECK(SelectTransfer(read) == SelectionStep::Native);
}

TEST_CASE("A gift can wait for its predecessor without reopening a cancelled ticket", "[holders][gift]")
{
    GiftWindow old{GiftOffer{3, customer}};
    const GiftOffer next{4, customer};
    CHECK(ReceiveGift(next, 3, old, true) == GiftNoticeStep::Finish);
    old.offer.cancelled = true;
    CHECK(ReceiveGift(next, 3, old, true) == GiftNoticeStep::Queue);
    old.next = next;
    auto cancel = next;
    cancel.cancelled = true;
    CHECK(ReceiveGift(cancel, 4, old, true) == GiftNoticeStep::CancelNext);
    const auto finish = PresentGift(old, {}, {}, 3, false, false, 5);
    CHECK(finish.action == GiftAction::Finish);
    CHECK(finish.releaseList);
    CHECK_FALSE(finish.complete);
    CHECK(finish.next == next);
    CHECK_FALSE(GiftStock(HolderRead{}));
    CHECK_FALSE(CanShowProvider(true, false));
    CHECK_FALSE(CanShowProvider(false, true));
}

TEST_CASE("A holder reports an unresolved mismatch once and resets after a good list", "[holders]")
{
    HolderRead read{77};
    const Bag wanted{{key, 1}};
    CHECK(CheckLoot(chest, read, wanted, 6).retry);
    const auto eighth = CheckLoot(chest, read, wanted, 7);
    CHECK(eighth.report);
    CHECK(eighth.ready);
    CHECK_FALSE(CheckLoot(chest, read, wanted, 8).report);
    read.items = wanted;
    CHECK(CheckLoot(chest, read, wanted, 8).attempts == 0);
    auto locked = key;
    locked.alias = SubjectId{0x100000001};
    CHECK(ClassifyHolderStack(locked) == HolderStack::Binding);
    locked.cannotWear = true;
    CHECK(ClassifyHolderStack(locked) == HolderStack::Ignore);
    CHECK_FALSE(AllowHolderWrite({}, locked, 1, true));
}

TEST_CASE("A partial holder movement credits only the crossed lists before a reader wait", "[holders]")
{
    HolderRead before{81, {}, {{key, 3}}};
    HolderRead after{81, {}, {{key, 2}}, false, 1};
    const HolderEdit edit{key, 3, -3};
    const auto first = NextList({}, edit, before, after, 1);
    REQUIRE(first.again);
    CHECK(first.moved == 1);
    CHECK(first.remaining == 2);
    CHECK_FALSE(NextList({}, edit, before, after, 32).again);
    const auto wait = NextList(first, {key, 2, -2}, after, {}, 2);
    CHECK(HolderCreditStep(wait) == TransferCredit::Partial);
    CHECK(HolderCreditStep(NextList({}, edit, before, {}, 1)) == TransferCredit::Wait);
    CHECK(HolderCreditStep(NextList({}, edit, before, before, 1)) == TransferCredit::Refuse);
    CHECK(ResolveStock(edit, before, after, false, 64).step == SaleStep::Rollback);
    CHECK(ResolveStock(edit, before, {}, false, 1).step == SaleStep::Wait);
    CHECK(ResolveStock(edit, before, {}, true, 1).step == SaleStep::Rollback);
    CHECK(ReturnIndex(3, 0) == 2);
    CHECK_FALSE(ReturnIndex(3, 64));
}

TEST_CASE("Holder returns precede queued scripts and a submitted trainer deposit is never repeated", "[holders]")
{
    const auto host = PlayerId{1};
    const auto guest = PlayerId{2};
    const ScriptAction move{ScriptOp::Price, guest, customer};
    const auto charge = QueueScript(host, move, Operation::WorldScript);
    CHECK(charge.sender == host);
    CHECK_FALSE(HoldersSettled({charge}, 0));
    CHECK(HoldersSettled({HolderOrder{guest, HolderRequest{}}}, 0));
    CHECK(NextHolder(1, 1) == HolderQueue::ReturnStock);
    const Tuition payment{customer, 4};
    HolderRead seen{50};
    seen.attempted = 1;
    const auto progress = FinishFee(payment, {}, 50, seen);
    CHECK(progress.next.submitted == 1);
    CHECK(progress.refresh);
    CHECK(FinishFee(payment, progress.next, 51, seen).step == FeeStep::Finish);
    seen.attempted = 0;
    CHECK(FinishFee(payment, progress.next, 51, seen).step == FeeStep::Wait);
    CHECK(PlanFee(payment, {kProviderAttempts - 1}, {}, {}).step == FeeStep::Exhausted);
}

TEST_CASE("Pending input delays a gift and each refusal has one turn per batch", "[holders][gift]")
{
    const auto busy = FinishMenu(1);
    CHECK_FALSE(busy.showGift);
    CHECK(busy.notices == std::array{MenuNotice::Barter, MenuNotice::Holder});
    const auto drained = FinishMenu(0);
    CHECK(drained.showGift);
    CHECK(drained.notices == busy.notices);
}
