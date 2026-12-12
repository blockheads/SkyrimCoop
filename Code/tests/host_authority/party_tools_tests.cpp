#include <Messages/PartyToolsMessages.h>
#include <fake/Party.h>
#include <tools/rules/Difficulty.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(Party, "The host orders its own chat behind a received guest line",
                 "[chat][req:general/own-game-first:R4][req:features/tools:R1]")
{
    REQUIRE(host.Tools().DrainChat().size() == 1);
    CHECK(guest.Tools().Submit("first").action == ChatAction::Ignore);
    Receive();
    CHECK(host.Tools().Submit("second").action == ChatAction::Ignore);
    host.Update(true);
    CHECK(host.Tools().DrainChat().empty());
    host.Update();
    CHECK(host.Tools().DrainChat().empty()); // Echoes take the ordinary notice path.
    Settle();
    const auto lines = host.Tools().DrainChat();
    REQUIRE(lines.size() == 2);
    CHECK(lines.front().speaker == ben);
    CHECK(lines.front().text == "first");
    CHECK(lines.back().speaker == ana);
    CHECK(lines.back().text == "second");
    CHECK(guest.Tools().DrainChat() == lines);
}

TEST_CASE_METHOD(Party, "Overlong, partial, stale and unbound chat cannot become a notice",
                 "[chat][router][req:features/tools:R1]")
{
    REQUIRE(host.Tools().DrainChat().size() == 1);
    Session sender(world, ben, ana);
    const auto input = host.Bind(ben);
    sender.Send(MessageFrom<RequestChatLine>({"hello"}));
    const auto bytes = sender.Outgoing().front().bytes;
    host.Bind(cy).Receive(bytes);
    input.Receive(bytes.substr(0, bytes.size() - 1));
    input.Receive(bytes + "x");
    sender.Send(MessageFrom<RequestChatLine>({std::string(kChatMaxLength + 1, 'a')}));
    sender.Send(MessageFrom<RequestChatLine>({"/leave"}));
    sender.Send(MessageFrom<RequestChatLine>({"\n\t"}));
    for (const auto& packet : sender.Outgoing())
        input.Receive(packet.bytes);
    Settle();
    CHECK(host.Tools().DrainChat().empty());
    CHECK(guest.Tools().DrainChat().empty());

    input.Receive(bytes);
    host.Leave(ben);
    input.Receive(bytes);
    Settle();
    const auto lines = host.Tools().DrainChat();
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().system);
    CHECK(lines.front().text.ends_with(" left the party."));
}

TEST_CASE_METHOD(Party, "A forged difficulty request reaches only its sender as a private refusal",
                 "[settings][chat][req:features/tools:R4]")
{
    REQUIRE(host.Tools().DrainChat().size() == 1);
    host.Tools().ChooseDifficulty(3);
    Settle();
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestDifficulty>({0}));
    host.Bind(ben).Receive(sender.Outgoing().front().bytes);
    Settle();
    CHECK(host.Tools().Difficulty() == 3);
    CHECK(guest.Tools().Difficulty() == 3);
    CHECK(host.Tools().DrainChat().empty());
    const auto lines = guest.Tools().DrainChat();
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().system);
    CHECK_FALSE(lines.front().perished);
    CHECK(lines.front().text == kHostDifficultyOnly);
}
