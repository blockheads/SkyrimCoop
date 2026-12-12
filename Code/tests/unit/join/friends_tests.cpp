#include <catch2/catch.hpp>
#include <join/SteamPort.h>
#include <join/rules/Friends.h>

using namespace Coop;

TEST_CASE("A full Steam name selects exactly one friend", "[steam][friends][req:features/session:R1]")
{
    SteamPort::FriendList friends{{11, "Ana"}, {12, "Ana Maria"}, {13, "Björn"}, {16, "   "}};
    CHECK(FindSteamFriend(friends, "ana") == 11);
    CHECK(FindSteamFriend(friends, "ANA maria") == 12);
    CHECK(FindSteamFriend(friends, "björn") == 13);
    CHECK(FindSteamFriend(friends, "An") == 0);
    CHECK(FindSteamFriend(friends, "Maria") == 0);
    CHECK(FindSteamFriend(friends, "12") == 0);
    CHECK(FindSteamFriend(friends, "") == 0);
    CHECK(FindSteamFriend(friends, "   ") == 0);

    friends.emplace(14, "ANA");
    CHECK(FindSteamFriend(friends, "Ana") == 0);
    friends.emplace(15, "Ana Maria");
    CHECK(FindSteamFriend(friends, "Ana Maria") == 0);
}
