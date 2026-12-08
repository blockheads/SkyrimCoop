#pragma once

#include <filesystem>
#include <memory>
#include <string>

struct Plugin;

// The plugin's start (main.cpp), in two steps SKSEPlugin_Load runs (skse_entry.cpp): hooks first, then services.
void InitPlugin(const std::filesystem::path& acGamePath, const std::string& aExeVersion);
void StartPlugin();
// The running plugin, reset by hot reload's unload (PluginUnload.cpp).
extern std::unique_ptr<Plugin> g_plugin;
