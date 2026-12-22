#pragma once

#include <filesystem>
#include <string>

namespace TestHarness
{
// The control directory, Data/SKSE/Plugins/SkyrimCoopHotReload<instance suffix>: scripts/coop_test.py
// writes boot.txt and session.txt there and reads status.json and rpc.json (the command socket's port).
class ControlFiles
{
public:
    void Configure(const std::filesystem::path& acPluginDirectory);
    [[nodiscard]] const std::filesystem::path& Directory() const noexcept { return m_directory; }

    // boot.txt holds one console command (e.g. `coc QASmoke`), run once the main menu is up.
    // The engine only runs the INI's sStartingConsoleCommand on shutdown in 1.6.1170.
    void PollBootCommand();
    // status.json, replaced atomically.
    void WriteStatus(const std::string& acStatus);

    [[nodiscard]] const std::string& BootCommand() const noexcept { return m_bootCommand; }

private:
    std::filesystem::path m_directory;
    std::string m_bootCommand;
    bool m_booted{};
};
} // namespace TestHarness
