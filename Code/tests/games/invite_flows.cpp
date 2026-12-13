#include <catch2/catch.hpp>
#include <fake/FakeSteam.h>
#include <join/SteamRoom.h>
#include <join/rules/Friends.h>
#include <join/rules/JoinPanel.h>
#include <network/Link.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("The host can open Steam's invite dialog or invite one named friend without it",
          "[steam][friends][req:features/session:R1]")
{
    constexpr uint64_t anaId = 76561198000000011ULL;
    constexpr uint64_t benId = 76561198000000012ULL;
    constexpr uint64_t bethId = 76561198000000013ULL;
    SteamHub hub;
    FakeSteam ana(hub, anaId, "Ana"), ben(hub, benId, "Ben"), beth(hub, bethId, "Beth");
    SteamPort& steam = ana;
    const auto server = Net::MakeLink();
    SteamRoom host(steam);
    REQUIRE(host.Host(server->ListenLocal(2)));
    // A second /invite or /steam can arrive before the first lobby callback.
    const auto busy = DecideJoinCommand({.room = host.GetStatus().state, .hasGame = true}, JoinCommand::Invite);
    CHECK(busy.action == JoinAction::Notify);
    CHECK_FALSE(busy.notice.empty());
    CHECK_FALSE(steam.OpenInviteOverlay(host.GetStatus().lobby));
    (void)host.Update(1);
    (void)host.Update(2);
    REQUIRE(host.GetStatus().state == SteamRoom::State::Hosting);
    const auto lobby = host.GetStatus().lobby;

    const auto empty = steam.GetFriends();
    REQUIRE(empty);
    CHECK(empty->empty());
    ana.friends.reset();
    CHECK_FALSE(steam.GetFriends());
    REQUIRE(steam.OpenInviteOverlay(lobby));
    CHECK(ana.inviteDialogs == std::vector<uint64_t>{lobby});
    CHECK(ben.invites.empty());
    CHECK(beth.invites.empty());

    ana.overlayEnabled = false;
    CHECK_FALSE(steam.OpenInviteOverlay(lobby));
    CHECK(ana.inviteDialogs.size() == 1);
    ana.friends = SteamPort::FriendList{{benId, ben.GetPersonaName()}, {bethId, beth.GetPersonaName()}};
    const auto friends = steam.GetFriends();
    REQUIRE(friends);
    REQUIRE(host.Invite(FindSteamFriend(*friends, "BEN")));
    REQUIRE(ben.invites.size() == 1);
    CHECK(ben.invites.front().first == lobby);
    CHECK(ben.invites.front().second == anaId);
    CHECK(beth.invites.empty());
    CHECK(ben.Poll().JoinRequests.empty());

    ben.ChooseJoin(lobby);
    REQUIRE(ben.Poll().JoinRequests == std::vector<uint64_t>{lobby});
    REQUIRE(ben.JoinLobby(lobby));
    CHECK_FALSE(ben.PollLobbyRequest().Done);
    REQUIRE(ben.PollLobbyRequest().Lobby == lobby);
    CHECK_FALSE(ben.OpenInviteOverlay(lobby));
    host.Stop();
    ana.overlayEnabled = true;
    CHECK_FALSE(steam.OpenInviteOverlay(lobby));
}
