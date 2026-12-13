#include <Messages/ConversationMessages.h>
#include <Messages/PartyToolsMessages.h>
#include <Messages/ToolMessages.h>
#include <dialogue/rules/Menu.h>
#include <fake/ConversationGames.h>
#include <fake/FakeDeveloper.h>
#include <fake/FixtureGame.h>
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
    host.UpdateAt(0, true);
    CHECK(host.Tools().DrainChat().empty());
    host.UpdateAt(0);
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

TEST_CASE("A guest command cannot borrow the host's character when its own copy is missing",
          "[dev-commands][req:features/tools:R6]")
{
    FakeDeveloper native;
    FixtureGame host{world, ana, ana, first,
                     {.inventory = native.inventory, .copies = &native.copies, .developer = &native}};
    REQUIRE(host.Join(ana, {first}));
    REQUIRE(host.Join(ben, {second}));
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<DevCommandRequest>({"/spawn wolf", first}));
    sender.Send(MessageFrom<DevCommandRequest>({"/spawn horse", first}));
    sender.Send(MessageFrom<DevCommandRequest>({"/killall", {second.actor, LifeId{1}}}));
    sender.Send(MessageFrom<DevCommandRequest>({"/spawn wolf", second}));
    sender.Send(MessageFrom<DevCommandRequest>({"/spawn horse", second}));
    sender.Send(MessageFrom<DevCommandRequest>({"/killall", second}));
    for (auto& packet : sender.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    for (int frame = 0; frame < 4; ++frame)
    {
        host.UpdateAt(0);
        host.BetweenFrames();
    }
    CHECK(native.lines.empty());
    CHECK_FALSE(native.horses);
    CHECK(native.kills == 1);
}

TEST_CASE_METHOD(ConversationGames, "A witness cannot take over the speaker with the participant's exact votes",
                 "[dialogue][req:features/dialogue:R1][req:features/dialogue:R5]")
{
    JoinThird();
    guest.Ask();
    Frame();
    const auto current = guest.Current();
    REQUIRE(current.participants == std::vector{ben});
    REQUIRE_FALSE(current.rows.empty());

    Session sender(world, cy, ana);
    for (const auto action : {DialogueAction::Force, DialogueAction::Pick, DialogueAction::Skip, DialogueAction::Leave})
        sender.Send(MessageFrom<RequestDialogueVote>(MakeVote(current, second, action)));
    for (auto& packet : sender.Outgoing())
        host.Bind(cy).Receive(std::move(packet.bytes));
    Frame();
    CHECK(home.Current() == current);
    CHECK(home.menu.starts.size() == 1);
    CHECK(home.menu.ends == 0);
    CHECK(home.menu.skips == 0);
    CHECK(home.menu.picks.empty());
    CHECK_FALSE(witness.menu.screen.open);

    guest.Press(DialogueAction::Pick);
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(home.menu.picks.front().player == ben);
}
