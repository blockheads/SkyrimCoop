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

TEST_CASE("HostObjects enforces authority on guest console commands", "[HostAuthority][Console]")
{
    Session session;
    const uint32_t cHostNpc = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    const uint32_t cOtherPlayer = session.Character(kOtherPeer);

    SECTION("valid guest spawn on sender player, host NPC edit, world object edit, and global command run")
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

    SECTION("host sender and unsafe/disallowed commands are rejected")
    {
        session.Receive(kHost, MakeCommand("setstage MQ101 10"));
        session.Receive(kPeer, MakeCommand("qqq"));
        session.Receive(kPeer, MakeCommand("bat evil"));
        session.Receive(kPeer, MakeCommand("save overwrite"));
        session.Receive(kPeer, MakeCommand("14.kill"));
        session.Receive(kPeer, MakeCommand("disable; qqq", 0, GameId(0, 0xC2CE8)));
        session.Receive(kPeer, MakeCommand("disable\nqqq", 0, GameId(0, 0xC2CE8)));
        session.Receive(kPeer, MakeCommand("disable\rqqq", 0, GameId(0, 0xC2CE8)));
        session.Receive(kPeer, MakeCommand("", 0, GameId(0, 0xC2CE8)));
        session.Receive(kPeer, MakeCommand(std::string(ConsoleCommandRequest::kMaxLine + 1, 'a')));

        CHECK(session.ConsoleCommands.empty());
    }

    SECTION("invalid targets and unauthorized commands on valid targets are rejected")
    {
        // Both actor and object targets set at once.
        session.Receive(kPeer, MakeCommand("placeatme 64B33 1", cPeerPlayer, GameId(0, 0xC2CE8)));
        // Targeting another player or an unknown actor id.
        session.Receive(kPeer, MakeCommand("kill", cOtherPlayer));
        session.Receive(kPeer, MakeCommand("kill", 99999));
        // Non-spawn command targeting sender's own character.
        session.Receive(kPeer, MakeCommand("kill", cPeerPlayer));
        // Targetless reference command without a world target.
        session.Receive(kPeer, MakeCommand("disable"));

        CHECK(session.ConsoleCommands.empty());
    }
}
