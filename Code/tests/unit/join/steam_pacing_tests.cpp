#include <catch2/catch.hpp>
#include <enet6/enet.h>
#include <join/SteamPort.h>
#include <join/rules/Steam.h>

using namespace Coop;

namespace
{
constexpr int32_t kEnetWindow = ENET_PROTOCOL_MAXIMUM_WINDOW_SIZE;

constexpr double WindowDrainMs(int32_t aRate)
{
    return 1000.0 * kEnetWindow / aRate;
}
} // namespace

TEST_CASE("Steam puts out ENet's whole window within one frame", "[steam-pacing]")
{
    constexpr double cFrameMs = 1000.0 / 60.0;
    CHECK(WindowDrainMs(SteamPort::kSendRate) < cFrameMs);
    // Steam's default (256 KB/s) and the first fix (1 MB/s): 250 and 62.5 ms, the tail past ENet's ~100 ms resend
    // timer on the duo; transfers stalled at both.
    CHECK_FALSE(WindowDrainMs(256 * 1024) < cFrameMs);
    CHECK_FALSE(WindowDrainMs(1024 * 1024) < cFrameMs);
}

TEST_CASE("Steam's send buffer holds ENet's whole window and more", "[steam-pacing]")
{
    // SendMessage refuses (k_EResultLimitExceeded) past the buffer: a refused datagram is one ENet resends.
    CHECK(SteamPort::kSendBuffer >= 8 * kEnetWindow);
}

TEST_CASE("Steam launch invites use the process command line then Steam Apps", "[steam][join]")
{
    CHECK(ParseConnectLobby(R"("C:\Games\Skyrim Special Edition\SkyrimSE.exe" +connect_lobby 109775241234567890)") ==
          109775241234567890ULL);
    CHECK(ParseConnectLobby("skse64_loader.exe +connect_lobby  42 -windowed") == 42);
    CHECK(ParseConnectLobby("SkyrimSE.exe -windowed") == 0);
    CHECK(ParseConnectLobby("+connect_lobby\t\"42\"", "+connect_lobby 91") == 42);
    CHECK(ParseConnectLobby("SkyrimSE.exe", "+connect_lobby 91") == 91);
    CHECK(ParseConnectLobby("+connect_lobby 3oops", "+connect_lobby 91") == 91);
    CHECK(ParseConnectLobby("+connect_lobby 18446744073709551615") == UINT64_MAX);
}

TEST_CASE("A partial flag or malformed Steam lobby never selects another lobby", "[steam][join]")
{
    CHECK(ParseConnectLobby("prefix+connect_lobby 42") == 0);
    CHECK(ParseConnectLobby("+connect_lobby42") == 0);
    CHECK(ParseConnectLobby("+connect_lobby") == 0);
    CHECK(ParseConnectLobby("+connect_lobby \"\"") == 0);
    CHECK(ParseConnectLobby("+connect_lobby -1") == 0);
    CHECK(ParseConnectLobby("+connect_lobby 0") == 0);
    CHECK(ParseConnectLobby("+connect_lobby 42xx") == 0);
    CHECK(ParseConnectLobby("+connect_lobby 18446744073709551617") == 0);
}
