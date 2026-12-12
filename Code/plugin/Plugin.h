#pragma once

#include <d3d11.h>

#include "CrashHandler.h"

// SKSE owns the plugin lifetime. A play session starts only after a world has loaded.
struct Plugin final
{
    Plugin();
    ~Plugin();

    Plugin(Plugin&&) = delete;
    Plugin(const Plugin&) = delete;
    Plugin& operator=(Plugin&&) = delete;
    Plugin& operator=(const Plugin&) = delete;

    // Every hook the plugin's files registered (Initializer), installed at SKSE's load.
    static void InstallHooks();
    // Finish process setup after installing the hooks.
    void Start();
    // Every frame (the Papyrus VM's update hook).
    void Update();

private:
    void ApplyNvidiaFix() noexcept;
    CrashHandler m_crashHandler;
    ID3D11Device* m_pDevice = nullptr;
};
