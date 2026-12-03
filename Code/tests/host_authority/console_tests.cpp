#include "session.h"

namespace
{
ConsoleCommandRequest MakeCommand(std::string aLine, uint32_t aActorId = 0, GameId aObject = {})
{
    ConsoleCommandRequest cmd;
    cmd.TargetActorId = aActorId;
    cmd.TargetObject = aObject;
    cmd.Line = std::move(aLine);
    return cmd;
}
} // namespace

TEST_CASE("HostObjects forwards valid guest console commands and drops malformed ones", "[HostAuthority][Console]")
{
    Session session;
    const uint32_t cHostNpc = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);

    SECTION("valid guest requests with actor, world object, or no target forward")
    {
        const ConsoleCommandRequest cSpawn = MakeCommand("placeatme 64B33 1", cPeerPlayer);
        const ConsoleCommandRequest cKillNpc = MakeCommand("kill", cHostNpc);
        const ConsoleCommandRequest cDisableChest = MakeCommand("disable", 0, GameId(0xFF, 0x101));
        const ConsoleCommandRequest cQuestStage = MakeCommand("setstage MQ101 10");

        session.Receive(kPeer, cSpawn);
        session.Receive(kPeer, cKillNpc);
        session.Receive(kPeer, cDisableChest);
        session.Receive(kPeer, cQuestStage);

        REQUIRE(session.ConsoleCommands.size() == 4);
        CHECK(session.ConsoleCommands[0] == cSpawn);
        CHECK(session.ConsoleCommands[1] == cKillNpc);
        CHECK(session.ConsoleCommands[2] == cDisableChest);
        CHECK(session.ConsoleCommands[3] == cQuestStage);
    }

    SECTION("host sender and malformed requests are ignored")
    {
        session.Receive(kHost, MakeCommand("setstage MQ101 10"));
        session.Receive(kPeer, MakeCommand("", 0, GameId(0, 0xC2CE8)));
        session.Receive(kPeer, MakeCommand(std::string(ConsoleCommandRequest::kMaxLine + 1, 'a')));
        session.Receive(kPeer, MakeCommand("disable\nqqq", 0, GameId(0, 0xC2CE8)));
        session.Receive(kPeer, MakeCommand("disable\rqqq", 0, GameId(0, 0xC2CE8)));
        session.Receive(kPeer, MakeCommand("placeatme 64B33 1", cPeerPlayer, GameId(0, 0xC2CE8)));

        CHECK(session.ConsoleCommands.empty());
    }
}
