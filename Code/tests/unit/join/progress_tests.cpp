#include <catch2/catch.hpp>
#include <join/rules/Progress.h>

using namespace Coop;

TEST_CASE("Only a real pending change starts the local checkpoint delay", "[join][progress][req:features/session:R2]")
{
    const ProgressFacts saved;
    auto seen = saved;
    CHECK(DecideProgress(saved, seen, {}, 90000).capture == ProgressCapture::Wait);

    seen.skills[4].experience = 1;
    const auto first = DecideProgress(saved, seen, {}, 90000);
    CHECK(first.capture == ProgressCapture::Wait);
    REQUIRE(first.dirtySince == 90000);
    seen.skills[4].experience = 2;
    seen.damage[1] = -23;
    const auto next = DecideProgress(saved, seen, first.dirtySince, 92999);
    CHECK(next.capture == ProgressCapture::Wait);
    CHECK(next.dirtySince == first.dirtySince);
    CHECK(DecideProgress(saved, seen, next.dirtySince, 93000).capture == ProgressCapture::Local);

    // Regeneration or a reversed change before the checkpoint leaves no work.
    const auto reverted = DecideProgress(saved, saved, first.dirtySince, 93000);
    CHECK_FALSE(reverted.dirtySince);
    CHECK(reverted.capture == ProgressCapture::Wait);
    CHECK(DecideProgress(saved, seen, first.dirtySince, 10).dirtySince == 10);
}

TEST_CASE("A milestone interrupts the local wait, including a replacement of the same size",
          "[join][progress][req:features/session:R2]")
{
    ProgressFacts saved;
    saved.spells = {10};
    saved.perks.emplace(23, 1);
    auto now = saved;
    SECTION("New name")
    {
        now.looks.name = "Ana";
    }
    SECTION("Tint-only race menu edit")
    {
        ++now.raceMenus;
    }
    SECTION("Level")
    {
        ++now.level;
    }
    SECTION("Perk rank")
    {
        now.perks.at(23) = 2;
    }
    SECTION("Spell swap")
    {
        now.spells = {11};
    }
    SECTION("Word unlock")
    {
        now.words = {42};
    }
    SECTION("Soul spent")
    {
        --now.souls;
    }
    SECTION("A book raised a skill")
    {
        ++now.skills[8].level;
    }
    SECTION("Legendary reset")
    {
        ++now.skills[8].legendary;
    }
    CHECK(DecideProgress(saved, now, 100, 101).capture == ProgressCapture::Report);
}

TEST_CASE("Ordinary activity, including clocks, cannot request a full report on each tick",
          "[join][progress][req:features/session:R2]")
{
    ProgressFacts saved;
    saved.effects.emplace(3, 1);
    saved.cooldowns.emplace(25, 20);
    auto now = saved;
    SECTION("Effect elapsed")
    {
        now.effects.at(3) = 2;
    }
    SECTION("Power ready")
    {
        now.cooldowns.clear();
    }
    SECTION("Hands")
    {
        now.magic[1] = 33;
    }
    SECTION("View")
    {
        now.firstPerson = true;
    }
    SECTION("Item or crafting menu closed")
    {
        ++now.menus;
    }
    CHECK(DecideProgress(saved, now, {}, 50000).capture == ProgressCapture::Wait);
    CHECK(DecideProgress(saved, now, 50000, 53000).capture == ProgressCapture::Local);
}

TEST_CASE("Save and departure read again and compare each destination's last successful sheet",
          "[join][progress][req:features/session:R2]")
{
    const ProgressFacts facts;
    for (const auto boundary : {ProgressBoundary::Save, ProgressBoundary::Exit})
    {
        CHECK(ProgressDue(100, 101, boundary));
        CHECK(DecideProgress(facts, facts, {}, 101, boundary).capture == ProgressCapture::Report);
    }
    CHECK_FALSE(ProgressDue(100, 101));
    CHECK(ProgressDue(100, 600));
    CHECK(ProgressDue({}, 0));
    CHECK(ProgressDue(1000, 10));

    CharacterSheet previous;
    previous.name = "Ben";
    previous.base = "abc";
    const auto waiting = DecideProgressWrites(ProgressCapture::Wait, previous, nullptr, nullptr);
    CHECK_FALSE(waiting.local);
    CHECK_FALSE(waiting.report);
    auto changed = previous;
    changed.base.back() = 'd';
    const auto checkpoint = DecideProgressWrites(ProgressCapture::Local, changed, &previous, &previous);
    CHECK(checkpoint.local);
    CHECK_FALSE(checkpoint.report);
    const auto flush = DecideProgressWrites(ProgressCapture::Report, changed, &changed, &previous);
    CHECK_FALSE(flush.local);
    CHECK(flush.report);
    const auto retry = DecideProgressWrites(ProgressCapture::Report, changed, &previous, &changed);
    CHECK(retry.local);
    CHECK_FALSE(retry.report);
    const auto duplicate = DecideProgressWrites(ProgressCapture::Report, changed, &changed, &changed);
    CHECK_FALSE(duplicate.local);
    CHECK_FALSE(duplicate.report);
    const auto initial = DecideProgressWrites(ProgressCapture::Report, changed, nullptr, nullptr);
    CHECK(initial.local);
    CHECK(initial.report);
}

TEST_CASE("An unchanged menu session leaves no local write, including after a failed read",
          "[join][progress][req:features/session:R2]")
{
    const ProgressFacts saved;
    auto now = saved;
    ++now.menus;
    const auto due = DecideProgress(saved, now, 0, 3000);
    REQUIRE(due.capture == ProgressCapture::Local);
    // The read was busy. Retain the baseline and the first observation time.
    const auto retry = DecideProgress(saved, now, due.dirtySince, 3500);
    REQUIRE(retry.capture == ProgressCapture::Local);
    CharacterSheet stored;
    stored.personal.globals[kMagicFavorites] = "ab";
    const auto unchanged = DecideProgressWrites(retry.capture, stored, &stored, nullptr);
    CHECK_FALSE(unchanged.local);
    CHECK_FALSE(unchanged.report);
    CHECK(DecideProgress(now, now, {}, 4000).capture == ProgressCapture::Wait);
    auto changed = stored;
    changed.personal.globals[kMagicFavorites] = "ac";
    CHECK(DecideProgressWrites(retry.capture, changed, &stored, nullptr).local);
}
