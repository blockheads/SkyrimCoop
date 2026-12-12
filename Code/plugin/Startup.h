#pragma once

#include <filesystem>
#include <memory>
#include <string>

struct Plugin;

// SKSEPlugin_Load installs the hooks before finishing process setup.
void InitPlugin(const std::filesystem::path& acGamePath, const std::string& aExeVersion);
void StartPlugin();
// The running plugin, reset by hot reload's unload (PluginUnload.cpp).
extern std::unique_ptr<Plugin> g_plugin;
