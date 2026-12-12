#pragma once
#include <join/InstallTypes.h>

namespace Coop::Native
{
// Call once at plugin load with BuildCommit() and SKSE's packed runtimeVersion and skseVersion.
void SetInstallInfo(std::string_view aBuild, GameVersions aVersions);
// Read on the game thread after Skyrim loads its plugins.
[[nodiscard]] LocalInstall ReadInstall();
} // namespace Coop::Native
