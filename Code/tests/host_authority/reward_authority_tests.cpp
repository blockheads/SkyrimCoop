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
    Story({.kind = Award::AddPerkPoints, .count = 5});
    Frame(3);
    send(hostId, second, 1);
    send(guestId, first, 1);
    send(guestId, second, 2);
    CHECK(host.PlayingCharacter(ben) == before);
    away.native.ready = true;
    now += 1000;
    Frame(12);
    const auto after = host.PlayingCharacter(ben);
    REQUIRE(after);
    CHECK(after->receivedThrough == 2);
    CHECK(after->sheet->perkPoints == 8);
    send(guestId, second, 2);
    CHECK(host.PlayingCharacter(ben) == after);
}
