#include "TestHarness/ControlFiles.h"

#include <Interface/ConsoleLines.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <PluginPaths.h>
#include <Play/Runtime.h>

#include <fstream>

namespace TestHarness
{
void ControlFiles::Configure(const std::filesystem::path& acPluginDirectory)
{
    m_directory = acPluginDirectory / ("SkyrimCoopHotReload" + PluginPaths::InstanceSuffix());
}

void ControlFiles::PollBootCommand()
{
    if (m_booted)
        return;
    if (m_bootCommand.empty())
    {
        std::ifstream file(m_directory / "boot.txt");
        std::getline(file, m_bootCommand);
    }
    // Loaded from the main menu, or hot reloaded: an earlier load ran the command.
    m_booted = Coop::Runtime::Ready();
    const auto* ui = UI::Get();
    if (m_booted || m_bootCommand.empty() || !ui || !ui->GetMenuOpen("Main Menu"))
        return;

    m_booted = true;
    spdlog::info("Boot command: {}", m_bootCommand);
    // Not through the console, where every condition the new game checks would print (docs/re/systems/console.md).
    if (_strnicmp(m_bootCommand.c_str(), "coc ", 4) == 0)
        PlayerCharacter::Get()->CenterOnCell(m_bootCommand.c_str() + 4, nullptr);
    else
        ConsoleLines::Execute(m_bootCommand.c_str());
}

void ControlFiles::WriteStatus(const std::string& acStatus)
{
    const auto cTemporary = m_directory / "status.json.tmp";
    const auto cDestination = m_directory / "status.json";
    std::ofstream output(cTemporary, std::ios::trunc);
    output << acStatus << '\n';
    output.close();
    if (output)
        MoveFileExW(cTemporary.c_str(), cDestination.c_str(), MOVEFILE_REPLACE_EXISTING);
}
} // namespace TestHarness
