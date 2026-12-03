#include "session.h"

TEST_CASE("HostObjects runs a guest's valid console command on the target and rejects invalid ones", "[HostAuthority][Console]")
{
    Session session;

    SECTION("guest console command is forwarded to RunConsoleOnTarget")
    {
        ConsoleCommandRequest request;
        request.TargetActorId = 7;
        request.TargetObject = GameId(0xFF, 0x101);
        request.Line = "placeatme 64B33 1";
        session.Receive(kPeer, request);
        REQUIRE(session.ConsoleCommands.size() == 1);
        CHECK(session.ConsoleCommands[0] == request);
    }

    SECTION("host sender is ignored")
    {
        ConsoleCommandRequest request;
        request.Line = "setstage MQ101 10";
        session.Receive(kHost, request);
        CHECK(session.ConsoleCommands.empty());
    }

    SECTION("empty, oversized, or multi-line commands are dropped")
    {
        ConsoleCommandRequest empty;
        empty.Line = "";
        session.Receive(kPeer, empty);

        ConsoleCommandRequest tooLong;
        tooLong.Line.assign(ConsoleCommandRequest::kMaxLine + 1, 'a');
        session.Receive(kPeer, tooLong);

        ConsoleCommandRequest withNewline;
        withNewline.Line = "disable\nqqq";
        session.Receive(kPeer, withNewline);

        ConsoleCommandRequest withReturn;
        withReturn.Line = "disable\rqqq";
        session.Receive(kPeer, withReturn);

        CHECK(session.ConsoleCommands.empty());
    }
}
