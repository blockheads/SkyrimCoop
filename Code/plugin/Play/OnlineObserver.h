#pragma once
#include <atomic>

namespace Coop
{
struct JoinPanel;
class NetworkGame;
struct SteamDirectory;
class SteamRoom;

namespace Runtime
{
using OnlineObserver = void (*)(SteamDirectory&, const SteamRoom&, const NetworkGame&, const JoinPanel&);
extern std::atomic<OnlineObserver> g_onlineObserver;
} // namespace Runtime
} // namespace Coop
