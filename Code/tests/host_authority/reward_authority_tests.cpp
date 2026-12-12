#include <Messages/CharacterSheetMessages.h>
#include <fake/RewardGames.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(RewardGames, "Only the offered character and current life can advance the next reward with a sheet",
                 "[rewards][authority]")
{
    Start();
    Join(away);
    away.native.ready = false;
    const auto send = [&](CharacterId id, ActorLife body, uint64_t through) {
        Session sender(world, ben, ana);
        auto sheet = Trained();
        sheet.perkPoints = 33;
        sender.Send(MessageFrom<RequestCharacterSheet>({id, body, sheet, through}));
        for (auto& packet : sender.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
        Frame();
    };
    const auto before = host.PlayingCharacter(ben);
    REQUIRE(before);
    send(guestId, second, 1);
    CHECK(host.PlayingCharacter(ben) == before);
    Story({.kind = Award::AddPerkPoints, .count = 3});
    Frame();
    REQUIRE(host.Grant({token, 1}));
    Story({.kind = Award::AddPerkPoints, .count = 5});
    Frame(3);
    send(hostId, second, 1);
    send(guestId, first, 1);
    send(guestId, second, 2); // The item is a barrier, even when another award follows it.
    send(guestId, second, 3);
    CHECK(host.PlayingCharacter(ben) == before);
    away.native.ready = true;
    now += 1000;
    Frame(12);
    const auto after = host.PlayingCharacter(ben);
    REQUIRE(after);
    CHECK(after->receivedThrough == 3);
    CHECK(after->bag.at(StackKey{token}) == 1);
    CHECK(after->sheet->perkPoints == 8);
    send(guestId, second, 3);
    CHECK(host.PlayingCharacter(ben) == after);
}

TEST_CASE_METHOD(RewardGames, "Practice can update only the sending character's current life and settled sheet",
                 "[progress][authority][req:party/each-players-own:R5]")
{
    Start();
    Join(away);
    const auto before = host.PlayingCharacter(ben);
    REQUIRE(before);
    const auto send = [&](CharacterId id, ActorLife body, SkillUpdates skills) {
        Session sender(world, ben, ana);
        sender.Send(MessageFrom<RequestSkillPractice>({id, body, std::move(skills)}));
        for (auto& packet : sender.Outgoing())
        {
            CHECK(packet.bytes.size() < 96);
            host.Bind(ben).Receive(std::move(packet.bytes));
        }
        Frame();
    };
    send(hostId, first, {{2, 99}});
    send(guestId, first, {{2, 88}});
    send(guestId, second, {{2, 4}, {18, 44}});
    CHECK(host.PlayingCharacter(ben) == before);
    CHECK(host.PlayingCharacter(ana)->sheet->skills[2].experience == 0);

    const auto old = host.SavingRecords();
    send(guestId, second, {{2, 4.25f}});
    auto expected = *before;
    expected.sheet->skills[2].experience = 4.25f;
    CHECK(host.PlayingCharacter(ben) == expected);
    const auto changed = host.SavingRecords();
    REQUIRE(changed);
    CHECK(changed != old);
    send(guestId, second, {{2, 4.25f}});
    CHECK(host.SavingRecords() == changed);

    away.native.deferred = true;
    Story({.kind = Award::AdvanceSkill, .amount = 4, .name = "OneHanded"});
    Frame(4);
    send(guestId, second, {{0, 4}});
    CHECK(host.PlayingCharacter(ben) == expected);
}
