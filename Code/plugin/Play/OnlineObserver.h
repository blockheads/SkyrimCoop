#pragma once
#include <atomic>

namespace Coop
{
struct JoinPanel;
class NetworkGame;
struct SteamPort;
class SteamRoom;

namespace Runtime
{
using OnlineObserver = void (*)(SteamPort&, const SteamRoom&, const NetworkGame&, const JoinPanel&);
extern std::atomic<OnlineObserver> g_onlineObserver;
} // namespace Runtime
} // namespace Coop
