#include <Forms/TESForm.h>
#include <TES.h>
#include <adapters/Saves/Install.h>
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <iterator>

namespace Coop::Native
{
namespace
{
std::string s_build;
GameVersions s_versions;

std::string PluginName(const Mod& acMod)
{
    // Mod describes only the first 104 bytes of the name. Copy the TESFile prefix for its full filename field.
    static_assert(offsetof(Mod, filename) == offsetof(TESFile, fileName));
    static_assert(sizeof(TESFile) <= sizeof(Mod));
    TESFile file{};
    std::memcpy(&file, &acMod, sizeof(file));
    const auto end = std::ranges::find(file.fileName, '\0');
    if (end == std::end(file.fileName))
        return {};
    return {file.fileName, end};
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
