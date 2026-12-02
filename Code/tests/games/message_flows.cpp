// The host's messages on every game (docs/design/party-model.md, rule 5; party-calls.md): a story's notification or
// message box shows on every game; a player's own action's shows on that player's game alone.
#include "Party.h"
#include "Fixtures.h"

#include <scripts/RoutedCallEvent.h>

using namespace PartyRules;

namespace
{
const LocalCall cNotification{
    .Class = "Debug", .Function = "Notification", .Arguments = {std::string("The ground shakes")}};

// Everyone stands in QASmoke: the host's game has the guest's character.
void InSmoke(FakeEngine& aEngine)
{
    constexpr uint32_t cSmoke = 0x00031D2E;
    aEngine.Actors.at(FakeEngine::kPlayer).Cell = cSmoke;
    aEngine.LoadCell(cSmoke);
}
} // namespace

SCENARIO("A story's notification shows on every game", "[messages]")
{
    Party party;
    World& host = party.Host();
    World& guest = party.Guest();

    party.WorldScript(host, cNotification);
    party.Until([&] { return !Party::Engine(guest).Messages.empty(); }, "the guest shows the host's notification");

    THEN("each game shows it once")
    {
        CHECK(Party::Engine(host).Messages == std::vector<std::string>{"The ground shakes"});
        CHECK(Party::Engine(guest).Messages == std::vector<std::string>{"The ground shakes"});
    }
}

SCENARIO("A message box a host quest shows reaches the guest", "[messages]")
{
    Party party;
    World& host = party.Host();
    World& guest = party.Guest();
    const LocalCall cBox{.Class = "Message", .Function = "Show", .Self = LocalForm{0x6A23B}};

    party.WorldScript(host, cBox);
    party.Until([&] { return !Party::Engine(guest).Messages.empty(); }, "the guest shows the host's quest box");
    CHECK(Party::Engine(host).Messages == std::vector<std::string>{"6A23B"});
    CHECK(Party::Engine(guest).Messages == std::vector<std::string>{"6A23B"});
}

SCENARIO("A host body script's message box stays on the host", "[messages]")
{
    Party party;
    World& host = party.Host();
    World& guest = party.Guest();
    const LocalCall cBox{.Class = "Message", .Function = "Show", .Self = LocalForm{0x6A23B}};

    party.As(host, [&] { Party::Engine(host).RunScript(cBox, 0, false, true); });
    party.WorldScript(host, cNotification);
    party.Until([&] { return !Party::Engine(guest).Messages.empty(); }, "the guest shows the marker notification");

    CHECK(Party::Engine(host).Boxes.size() == 1);
    CHECK(Party::Engine(guest).Boxes.empty());
    CHECK(Party::Engine(guest).Messages == std::vector<std::string>{"The ground shakes"});
}

SCENARIO("A player's own action's notification stays on that player's game", "[messages]")
{
    Party party;
    World& host = party.Host();
    World& guest = party.Guest();

    party.As(guest, [&] { Party::Engine(guest).RunScript(cNotification, 0x14); });
    party.WorldScript(host, {.Class = "Debug", .Function = "Notification", .Arguments = {std::string("after")}});
    party.Until([&] { return Party::Engine(guest).Messages.size() == 2; },
                "the guest shows the host's later notification");

    THEN("the host never showed the guest's")
    CHECK(Party::Engine(host).Messages == std::vector<std::string>{"after"});
}

SCENARIO("A script equipping the player is no message of the party's", "[messages]")
{
    Party party;
    World& host = party.Host();
    World& guest = party.Guest();

    party.WorldScript(
        host, {.Class = "Actor", .Function = "EquipItem", .Self = LocalForm{0x14}, .Arguments = {LocalForm{0x12EB7}}});
    party.WorldScript(host, cNotification);
    party.Until([&] { return !Party::Engine(guest).Messages.empty(); }, "the guest shows the notification after it");
    CHECK(Party::Engine(guest).Messages == std::vector<std::string>{"The ground shakes"});
}

SCENARIO("A story's message box: the host answers, the guest's copy closes with its answer", "[messages]")
{
    Party party;
    World& host = party.Host();
    World& guest = party.Guest();
    const LocalCall cBox{.Class = "Message", .Function = "Show", .Self = LocalForm{0x6A23B}};

    party.WorldScript(host, cBox);
    party.Until([&] { return !Party::Engine(guest).Boxes.empty(); }, "the guest shows the host's box");
    const uint32_t cHostBox = Party::Engine(host).Boxes.begin()->first;
    const uint32_t cGuestBox = Party::Engine(guest).Boxes.begin()->first;

    WHEN("the host's player presses its second button")
    {
        party.As(host, [&] { Party::Engine(host).AnswerBox(cHostBox, 1); });
        party.Until([&] { return Party::Engine(guest).Boxes.empty(); }, "the guest's box closes");
        THEN("the guest's copy got the host's answer")
        CHECK(Party::Engine(guest).Answers.at(cGuestBox) == 1);
    }
    WHEN("the guest presses its own copy first")
    {
        party.As(guest, [&] { Party::Engine(guest).AnswerBox(cGuestBox, 0); });
        THEN("the host's box still waits for the host") CHECK(Party::Engine(host).Boxes.contains(cHostBox));
        AND_WHEN("the host answers")
        {
            party.As(host, [&] { Party::Engine(host).AnswerBox(cHostBox, 1); });
            party.WorldScript(host, cNotification);
            party.Until(
                [&] {
                    return !Party::Engine(guest).Messages.empty() &&
                           Party::Engine(guest).Messages.back() == "The ground shakes";
                },
                "the guest sees the host's later notification");
            THEN("the guest's own answer stands") CHECK(Party::Engine(guest).Answers.at(cGuestBox) == 0);
        }
    }
}

SCENARIO("A guest's action's message box shows on its game only", "[messages]")
{
    // relief-takes-client-relics: the host's script runs for the guest's character; its Message.Show goes to the
    // guest's game, which shows it as its own player's and sends nothing back.
    Party party(1, InSmoke);
    World& host = party.Host();
    World& guest = party.Guest();
    party.Until([&] { return PlayerCopy(Party::Engine(host)) != 0; }, "the host's game has the guest's player");
    const uint32_t cCopy = PlayerCopy(Party::Engine(host));

    party.As(host, [&] { Party::Engine(host).RunScript({.Class = "Message", .Function = "Show", .Self = LocalForm{0x8B0E3}}, cCopy); });
    party.WorldScript(host, cNotification); // a marker after it
    party.Until([&] { return Party::Engine(guest).Messages.size() == 2; }, "the guest shows the box and the marker");
    // The guest's marker after it: the host has had whatever the guest sent before.
    party.WorldScript(guest, {.Class = "Debug", .Function = "Notification", .Arguments = {std::string("guest's")}});
    party.Until([&] { return Party::Engine(host).Messages.size() >= 2; }, "the host shows the guest's marker");

    THEN("the host shows only the markers")
    CHECK(Party::Engine(host).Messages == std::vector<std::string>{"The ground shakes", "guest's"});
}

SCENARIO("A third-party SKSE native stays local and is refused across all incoming dispatch paths", "[messages]")
{
    Party party(1, InSmoke);
    World& host = party.Host();
    World& guest = party.Guest();
    party.Until([&] { return PlayerCopy(Party::Engine(host)) != 0; }, "the host's game has the guest's player");
    const uint32_t cCopy = PlayerCopy(Party::Engine(host));
    const LocalCall cThirdParty{.Class = "JZCL_TCCHelperFunctions", .Function = "FillBookListSKSE"};

    // Outgoing/local call on guest stays local; wait for marker on host before sending incoming calls.
    party.WorldScript(guest, cThirdParty);
    party.WorldScript(guest, {.Class = "Debug", .Function = "Notification", .Arguments = {std::string("local-done")}});
    party.Until([&] { return !Party::Engine(host).Messages.empty(); }, "host sees guest marker");
    CHECK(Party::Engine(host).Messages == std::vector<std::string>{"local-done"});
    CHECK(Party::Engine(guest).Messages == std::vector<std::string>{"0", "local-done"});

    party.As(host, [&] {
        host.GetRunner().Trigger(RoutedCallEvent{.To = CallTo::kOthers, .Call = cThirdParty});
        Party::Engine(host).Waiting.insert(7001);
        host.GetRunner().Trigger(RoutedCallEvent{.To = CallTo::kOwner, .GuestFormId = cCopy, .ReplyId = 7001, .Call = cThirdParty});
    });
    party.As(guest, [&] {
        Party::Engine(guest).Waiting.insert(7002);
        guest.GetRunner().Trigger(RoutedCallEvent{.To = CallTo::kHost, .ReplyId = 7002, .Call = cThirdParty});
    });
    party.WorldScript(guest, {.Class = "Debug", .Function = "Notification", .Arguments = {std::string("guest-after")}});
    party.WorldScript(host, {.Class = "Debug", .Function = "Notification", .Arguments = {std::string("host-after")}});

    party.Until(
        [&] {
            const auto& hostMsgs = Party::Engine(host).Messages;
            const auto& guestMsgs = Party::Engine(guest).Messages;
            return Party::Engine(host).ScriptReturns.contains(7001) &&
                   Party::Engine(guest).ScriptReturns.contains(7002) &&
                   std::ranges::find(hostMsgs, "guest-after") != hostMsgs.end() &&
                   std::ranges::find(guestMsgs, "host-after") != guestMsgs.end();
        },
        "refused replies and post-markers arrive on both games");

    CHECK(std::ranges::count(Party::Engine(host).Messages, "0") == 0);
    CHECK(std::ranges::count(Party::Engine(guest).Messages, "0") == 1);
    CHECK(std::holds_alternative<std::monostate>(Party::Engine(host).ScriptReturns.at(7001)));
    CHECK(std::holds_alternative<std::monostate>(Party::Engine(guest).ScriptReturns.at(7002)));
}

SCENARIO("A guest's Message.Show follows BGSMessage::flags: modal boxes stay local while non-startup HUD notices relay", "[messages]")
{
    Party party;
    World& host = party.Host();
    World& guest = party.Guest();
    Party::Engine(host).HudMessages.insert(0xFE874857);
    Party::Engine(guest).HudMessages.insert(0xFE874857);

    const LocalCall cModalBox{.Class = "Message", .Function = "Show", .Self = LocalForm{0xFE92C81D}};
    const LocalCall cHudNotice{.Class = "Message", .Function = "Show", .Self = LocalForm{0xFE874857}};

    party.WorldScript(guest, cModalBox);
    party.As(guest, [&] { Party::Engine(guest).RunScript(cHudNotice, 0, false, false, false, true); });
    party.WorldScript(guest, cHudNotice);
    party.Until([&] { return !Party::Engine(host).Messages.empty(); }, "the host shows the guest's non-startup HUD Message.Show");

    CHECK(Party::Engine(guest).Boxes.size() == 1);
    CHECK(Party::Engine(host).Boxes.empty());
    CHECK(Party::Engine(host).Messages == std::vector<std::string>{"FE874857"});
}

SCENARIO("A host startup lifecycle message box stays on the host while a normal story box reaches the guest", "[messages]")
{
    Party party;
    World& host = party.Host();
    World& guest = party.Guest();
    const LocalCall cStartupBox{.Class = "Message", .Function = "Show", .Self = LocalForm{0xFE92C81D}};
    const LocalCall cStoryBox{.Class = "Message", .Function = "Show", .Self = LocalForm{0x000E5F51}};

    party.As(host, [&] { Party::Engine(host).RunScript(cStartupBox, 0, false, false, false, true); });
    party.WorldScript(host, cStoryBox);
    party.Until([&] { return !Party::Engine(guest).Boxes.empty(); }, "the guest shows the host's story box");

    CHECK(Party::Engine(host).Boxes.size() == 2);
    CHECK(Party::Engine(guest).Boxes.size() == 1);
    CHECK(Party::Engine(guest).Messages == std::vector<std::string>{"E5F51"});

    const uint32_t cStoryHostBox = Party::Engine(host).Boxes.rbegin()->first;
    party.As(host, [&] { Party::Engine(host).AnswerBox(cStoryHostBox, 0); });
    party.Until([&] { return Party::Engine(guest).Boxes.empty(); }, "the guest's story box closes when the host answers");
}
