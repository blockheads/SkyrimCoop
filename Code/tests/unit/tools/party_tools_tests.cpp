#include <array>
#include <catch2/catch.hpp>
#include <limits>
#include <party/OwnershipTypes.h>
#include <party/PaymentTypes.h>
#include <tools/rules/Chat.h>
#include <tools/rules/Difficulty.h>
#include <tools/rules/Roster.h>

using namespace Coop;

namespace
{
constexpr PlayerId host{5}, guest{3}, local{7};
constexpr ActorLife first{SubjectId{1}, LifeId{4}}, second{SubjectId{2}, LifeId{6}};
} // namespace

TEST_CASE("Chat preserves literal text and complete UTF-8 characters on one line", "[chat][req:features/tools:R1]")
{
    CHECK(ChatText("  <b>1 < 2</b>  ") == "  <b>1 < 2</b>  ");
    CHECK(ChatText("one\ntwo\tthree\x7f") == "onetwothree");
    CHECK(ChatText("one\xe2\x80\xa8two\xe2\x80\xae!") == "onetwo!");
    CHECK(ChatText("x\xc0\x80y") == "x");
    CHECK(ChatText("x\xed\xa0\x80y") == "x");
    CHECK(ChatText("x\xf4\x90\x80\x80y") == "x");
    for (const std::string letter : {"\xc3\xa9", "\xe2\x82\xac", "\xf0\x9f\x98\x80"})
    {
        const std::string prefix(kChatMaxLength - letter.size(), 'a');
        CHECK(ChatText(prefix + letter + "!") == prefix + letter);
        const auto full = prefix + "b";
        CHECK(ChatText(full + letter) == full);
    }
    CHECK(PartyName("onlineHOST: staff", guest) == "Player 3");
    CHECK(PartyName(" \r\n", guest, "Ria") == "Ria");
    CHECK_FALSE(DecideSpeech({}, true, "hello"));
    CHECK_FALSE(DecideSpeech(guest, false, "hello"));
    CHECK_FALSE(DecideSpeech(guest, true, "\n/leave"));
    CHECK_FALSE(DecideSpeech(guest, true, "\r \t"));
    CHECK_FALSE(DescribeSpeech({guest, "hello"}, nullptr));
}

TEST_CASE("A party find names the finder and a story gift speaks for the party",
          "[party-items][chat][req:features/tools:R2]")
{
    const PartyProfile finder{second, "Lydia"};
    StackKey sword{ItemId{0x12eb7}};
    CHECK(DescribePartyItem(sword, "Iron Sword", &finder) == "Lydia found Iron Sword for the party");
    CHECK(DescribePartyItem(sword, "Iron Sword", nullptr) == "The party received Iron Sword");
    sword.quest = true;
    sword.name = "[Q] Winter's\nEdge";
    CHECK(DescribePartyItem(sword, "Iron Sword", &finder) == "Lydia found Winter'sEdge for the party");
    sword.name = "  ";
    CHECK(DescribePartyItem(sword, "Iron Sword", &finder) == "Lydia found Iron Sword for the party");
    CHECK(DescribePartyItem(StackKey{ItemId{33}}, {}, nullptr) == "The party received item 33");
    const auto longLine = DescribePartyItem(sword, std::string(kChatMaxLength, 'a'), &finder);
    CHECK(longLine.size() <= kChatMaxLength);
    CHECK(longLine.starts_with("Lydia found "));
}

TEST_CASE("Only a new story item is announced as received, including a key given by the story",
          "[party-items][chat][req:features/tools:R2][req:party/the-partys:R4]")
{
    const ItemId key{0x93b08};
    const std::array missing{Holding{host, 0}, Holding{guest, 1}};
    const std::array held{Holding{host, 0}, Holding{guest, 0}};
    CHECK(AnnounceGift(GrantCause::Story, key, missing));
    CHECK_FALSE(AnnounceGift(GrantCause::Personal, key, missing));
    CHECK_FALSE(AnnounceGift(GrantCause::Story, key, held));
    CHECK_FALSE(AnnounceGift(GrantCause::Story, kGold, missing));
}

TEST_CASE("Only local commands reach Steam and refusals stay local", "[chat][steam][req:features/tools:R2]")
{
    const auto invite = ParseCommand("/InViTe  Ria the  Bold   ");
    CHECK(invite.action == ChatAction::Invite);
    CHECK(invite.text == "Ria the  Bold");
    CHECK(ParseCommand("/steam invite Anna Maria").text == "Anna Maria");
    CHECK(ParseCommand("/steam").action == ChatAction::Steam);
    CHECK(ParseCommand("/leave").action == ChatAction::Leave);
    CHECK(ParseCommand("/steam LEAVE").action == ChatAction::Leave);
    for (const auto command : {"/invite ", "/steam invite", "/leave Ria", "/steam bad", "/nothing", "/le\nave"})
        CHECK(ParseCommand(command).action == ChatAction::Notify);
    CHECK(ParseCommand("/invite " + std::string(kChatMaxLength, 'a')).action == ChatAction::Notify);
    CHECK(ParseCommand("").action == ChatAction::Ignore);
    CHECK(DecideCommand("/invite Ria", false, false, {}).action == ChatAction::Invite);
    CHECK(DecideCommand("hello", false, false, {}).action == ChatAction::Notify);
    CHECK(DecideCommand("hello", true, false, {}).action == ChatAction::Say);
}

TEST_CASE("Names may coincide while roster identities, life, health and host status remain distinct",
          "[party][req:features/tools:R3]")
{
    const CharacterSheet sheet{"Ria", 12};
    const auto member = DescribeMember(guest, second, true, &sheet, nullptr);
    CHECK(member.health == -1.f);
    ActorRecord actor{guest, true, {second}};
    actor.actor.state = {26, {150, 50, 130}};
    actor.actor.looks.name = "\r";
    const auto seen = ObserveMember(&member, actor);
    REQUIRE(seen);
    CHECK(seen->health == Approx(.65));
    CHECK(seen->level == 26);
    CHECK(seen->name == "Ria");
    actor.player = false;
    CHECK_FALSE(ObserveMember(&member, actor));
    actor.player = true;
    actor.actor.body = first;
    CHECK_FALSE(ObserveMember(&member, actor));

    const PartyProfiles members{{host, {first, "Ria", 1}}, {guest, *seen}, {local, {}}};
    const auto rows = DescribeRoster(members, local, host);
    REQUIRE(rows.size() == 2);
    CHECK(rows.front().player == host);
    CHECK(rows.front().host);
    CHECK(rows.back().player == guest);
    CHECK_FALSE(rows.back().host);
    CHECK(PlayerOf(members, second) == guest);
    CHECK(PlayerOf(members, {second.actor, LifeId{7}}) == PlayerId{});

    auto state = actor.actor.state;
    state.health.current = 300;
    CHECK(PartyHealth(state) == 1.f);
    state.health.current = -10;
    CHECK(PartyHealth(state) == 0.f);
    state.health.current = std::numeric_limits<float>::quiet_NaN();
    CHECK(PartyHealth(state) == -1.f);
    state.dead = true;
    CHECK(PartyHealth(state) == 0.f);
    auto broken = *seen;
    broken.health = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(CanShowMember(nullptr, {guest, broken}));
}

TEST_CASE("Only live changes say who joined, left or died", "[chat][death][req:features/tools:R2]")
{
    const PartyProfile alive{first, "Ana", 4, 1.f}, killer{second, "Ria"};
    const auto dead = WithLife(alive, first, false);
    CHECK_FALSE(MemberNotice(nullptr, {host, dead}, guest));
    CHECK_FALSE(MemberNotice(nullptr, {host, alive, true}, host));
    CHECK_FALSE(MemberNotice(&alive, {host, alive, true}, guest));
    CHECK_FALSE(MemberNotice(&dead, {host, dead}, guest));
    CHECK_FALSE(CanShowMember(&dead, {host, alive}));
    CHECK_FALSE(MemberNotice(&alive, {host, WithLife(alive, {first.actor, LifeId{8}}, false)}, guest));
    const auto death = MemberNotice(&alive, {host, dead}, host, &killer);
    REQUIRE(death);
    CHECK(death->text == "Ana was killed by Ria.");
    CHECK(death->system);
    CHECK(death->perished);
    CHECK(DescribeDeath(dead, &alive).text == "Ana has perished.");
    CHECK_FALSE(MemberNotice(nullptr, {host, {}}, guest));
}

TEST_CASE("Host difficulty names and a guest's original setting survive edits", "[settings][req:features/tools:R4]")
{
    for (uint32_t value = 0; value < 6; ++value)
    {
        CHECK(DifficultyNumber(DifficultyName(value)) == value);
        CHECK(DifficultyNumber(std::to_string(value)) == value);
    }
    CHECK(DifficultyName(2) == "Adept");
    CHECK(DifficultyName(6).empty());
    CHECK_FALSE(DifficultyNumber("6"));
    CHECK_FALSE(DifficultyNumber("-1"));
    CHECK(ParseCommand("/difficulty lEGEndary").difficulty == 5);
    CHECK(ParseCommand("/difficulty easy").action == ChatAction::Notify);
    CHECK(DecideCommand("/difficulty", true, false, 2).text == "Difficulty is Adept.");
    CHECK(DecideCommand("/difficulty 0", true, false, 2).action == ChatAction::Notify);
    CHECK(DecideCommand("/difficulty 0", true, true, 2).action == ChatAction::SetDifficulty);
    CHECK(DecideDifficulty(host, guest, 4, {}) == DifficultyStep::Refuse);
    CHECK(DecideDifficulty(host, host, 6, {}) == DifficultyStep::Ignore);
    CHECK(DecideDifficulty(host, host, 4, 4) == DifficultyStep::Ignore);
    CHECK(DecideDifficulty(host, host, 0, 4) == DifficultyStep::Publish);

    auto change = FollowDifficulty(1, 1, {});
    CHECK_FALSE(change.apply);
    REQUIRE(change.previous == 1);
    change = FollowDifficulty(1, 5, change.previous);
    CHECK(change.apply == 5);
    change = FollowDifficulty(0, 5, change.previous);
    CHECK(change.apply == 5);
    CHECK(change.previous == 1);
    change = FollowDifficulty(5, {}, change.previous);
    CHECK(change.apply == 1);
    CHECK_FALSE(change.previous);
    CHECK_FALSE(FollowDifficulty(1, {}, {}).apply);
}

TEST_CASE("Native host settings seed the party and chat changes do not echo", "[settings][req:features/tools:R4]")
{
    constexpr WorldId world{1}, reload{2};
    auto step = SyncDifficulty({}, world, true, {}, 0);
    CHECK(step.publish == 0);
    CHECK_FALSE(step.apply);
    step = SyncDifficulty(step, world, true, {}, {});
    CHECK_FALSE(step.publish);
    step = SyncDifficulty(step, world, true, 0, {});
    CHECK_FALSE(step.apply);

    step = SyncDifficulty(step, world, true, 4, {});
    CHECK(step.apply == 4);
    CHECK_FALSE(step.publish);
    step = SyncDifficulty(step, world, true, 4, 4);
    CHECK_FALSE(step.publish);

    // The menu went back to 4 before the host's notice for 3 made the round trip.
    step = SyncDifficulty(step, world, true, 4, 3);
    CHECK(step.publish == 3);
    step = SyncDifficulty(step, world, true, 4, 4);
    CHECK(step.publish == 4);
    step = SyncDifficulty(step, world, true, 3, {});
    CHECK_FALSE(step.apply);
    step = SyncDifficulty(step, world, true, 4, {});
    CHECK_FALSE(step.apply);
    CHECK_FALSE(step.publish);

    // A load can write a different number and replace the player before the party notice arrives.
    step = SyncDifficulty(step, reload, true, {}, 1);
    CHECK(step.apply == 4);
    CHECK_FALSE(step.publish);
    // The host may have accepted a chat edit just before the old local inbox was replaced.
    step = SyncDifficulty(step, reload, true, 5, {});
    CHECK(step.apply == 5);
    CHECK_FALSE(step.publish);
    CHECK_FALSE(SyncDifficulty({}, world, true, {}, 6).publish);

    // If the first seed was still in the old world's inbox, it must reach the new host.
    const auto seed = SyncDifficulty({}, world, true, {}, 2);
    CHECK(SyncDifficulty(seed, reload, true, {}, 1).publish == 2);
    CHECK(SyncDifficulty(seed, reload, true, 0, 1).apply == 0);
}

TEST_CASE("A visiting player keeps the original choice through arrival and host reloads",
          "[settings][req:features/tools:R4]")
{
    constexpr WorldId world{1}, reload{2};
    constexpr uint32_t personal = 0;
    // Even a cancelled arrival can have replaced the player. The INI value alone cannot prove a match.
    CHECK(FollowDifficulty({}, {}, personal).apply == personal);

    auto step = SyncDifficulty({}, world, false, {}, 2);
    CHECK_FALSE(step.apply);
    CHECK_FALSE(step.publish);
    step = SyncDifficulty(step, world, false, 4, {});
    CHECK(step.apply == 4);
    CHECK_FALSE(step.publish);

    const auto edit = FollowDifficulty(1, step.value, personal);
    CHECK(edit.apply == 4);
    CHECK(edit.previous == personal);
    CHECK_FALSE(FollowDifficulty(4, step.value, personal).apply);
    step = SyncDifficulty(step, world, false, 5, {});
    CHECK(step.apply == 5);
    CHECK(SyncDifficulty(step, reload, false, 5, {}).apply == 5);
    step = SyncDifficulty(step, reload, false, {}, 3);
    CHECK(step.apply == 5);
    CHECK_FALSE(step.publish);
    step = SyncDifficulty(step, reload, false, 5, {});
    CHECK_FALSE(step.apply);
    CHECK_FALSE(step.publish);
    CHECK(FollowDifficulty({}, {}, edit.previous).apply == personal);
}

TEST_CASE("Travel commands are party inputs for either player", "[tools][travel][req:features/tools:R6]")
{
    CHECK(DecideCommand("/tpa", false, false, {}).action == ChatAction::Notify);
    CHECK(DecideCommand("/tpa", true, false, {}).action == ChatAction::Gather);
    CHECK(DecideCommand("/teleportall", true, true, {}).action == ChatAction::Gather);
    CHECK(ParseCommand("/tpa Ben").action == ChatAction::Notify);
    CHECK(ParseCommand("/leash").action == ChatAction::Leash);
    CHECK_FALSE(ParseCommand("/leash").leash.has_value());
    CHECK(DecideCommand("/leash off", true, false, {}).leash == false);
    CHECK(DecideCommand("/leash ON", true, true, {}).leash == true);
    CHECK(ParseCommand("/leash off now").action == ChatAction::Notify);
}
