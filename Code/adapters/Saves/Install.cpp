#include <TES.h>
#include <adapters/Saves/Install.h>
#include <algorithm>
#include <cstddef>
#include <iterator>

namespace Coop::Native
{
namespace
{
std::string s_build;
GameVersions s_versions;

std::string PluginName(const Mod& acMod)
{
    const auto end = std::ranges::find(acMod.filename, '\0');
    if (end == std::end(acMod.filename))
        return {};
    return {acMod.filename, end};
}
} // namespace

void SetInstallInfo(std::string_view aBuild, GameVersions aVersions)
{
    s_build = aBuild;
    s_versions = aVersions;
}

LocalInstall ReadInstall()
{
    LocalInstall install{s_build, s_versions, {}};
    auto* manager = ModManager::Get();
    if (!manager)
        return install;

    for (const auto* mod : manager->mods)
    {
        if (!mod || !mod->IsLoaded())
            continue;
        install.plugins.ModList.push_back({PluginName(*mod), mod->GetId(), mod->IsLite()});
    }
    return install;
}
} // namespace Coop::Native
