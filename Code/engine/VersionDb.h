#pragma once

#include <NoCopyMove.h>

#include <type_traits>

#include <windows.h>
#include "AddressLibrary.h"
#include "RuntimeVersion.h"
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <map>
#include <stdio.h>


class VersionDb
{
public:
    VersionDb() = default;

    static VersionDb& Get();

private:
    std::map<unsigned long long, unsigned long long> _data;
    std::map<unsigned long long, unsigned long long> _rdata;
    int _ver[4]{};
    std::string _verStr;
    std::string _moduleName;
    unsigned long long _base{};

    static void* ToPointer(unsigned long long v) { return reinterpret_cast<void*>(v); }

    static unsigned long long FromPointer(void* ptr) { return reinterpret_cast<unsigned long long>(ptr); }

    static bool ParseVersionFromString(const char* ptr, int& major, int& minor, int& revision, int& build) { return sscanf_s(ptr, "%d.%d.%d.%d", &major, &minor, &revision, &build) == 4 && ((major != 1 && major != 0) || minor != 0 || revision != 0 || build != 0); }

public:
    [[nodiscard]] const std::string& GetModuleName() const { return _moduleName; }
    [[nodiscard]] const std::string& GetLoadedVersionString() const { return _verStr; }

    [[nodiscard]] const std::map<unsigned long long, unsigned long long>& GetOffsetMap() const { return _data; }

    [[nodiscard]] void* FindAddressById(unsigned long long id) const
    {
        const unsigned long long b = _base;
        if (b == 0)
            return nullptr;

        unsigned long long offset = 0;
        if (!FindOffsetById(id, offset))
            return nullptr;

        return ToPointer(b + offset);
    }

    bool FindOffsetById(unsigned long long id, unsigned long long& result) const
    {
        const auto itr = _data.find(id);
        if (itr != _data.end())
        {
            result = itr->second;
            return true;
        }
        return false;
    }

    bool FindIdByOffset(unsigned long long offset, unsigned long long& result) const
    {
        const auto itr = _rdata.find(offset);
        if (itr == _rdata.end())
            return false;

        result = itr->second;
        return true;
    }

    void Clear()
    {
        _data.clear();
        _rdata.clear();
        for (int i = 0; i < 4; i++)
            _ver[i] = 0;
        _moduleName = std::string();
        _base = 0;
    }

    bool Load(const std::filesystem::path& acGamePath, const std::string& acExeVersion)
    {
        int major = 0;
        int minor = 0;
        int revision = 0;
        int build = 0;

        if (!ParseVersionFromString(acExeVersion.c_str(), major, minor, revision, build))
        {
            return false;
        }

        return Load(acGamePath, major, minor, revision, build);
    }

    bool Load(const std::filesystem::path& acGamePath, int major, int minor, int revision, int build)
    {
        Clear();

        char fileName[256];
        _snprintf_s(fileName, 256, "versionlib-%d-%d-%d-%d.bin", major, minor, revision, build);

        std::ifstream file(acGamePath / "Data" / "SKSE" / "Plugins" / fileName, std::ios::binary);
        if (!file.good())
            return false;

        AddressLibrary::Data data;
        if (!AddressLibrary::Load(file, {major, minor, revision, build}, data))
            return false;
        _data = std::move(data.Offsets);
        _moduleName = std::move(data.Module);
        const int version[]{major, minor, revision, build};
        std::copy_n(version, 4, _ver);
        _verStr = std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(revision) + "." + std::to_string(build);
        _base = reinterpret_cast<unsigned long long>(GetModuleHandleW(nullptr));
        for (const auto& [id, offset] : _data)
            _rdata.emplace(offset, id);

        return true;
    }

};

// Data at an Address Library ID. An engine function is an ENGINE_FUNCTION, typed in Code/engine/Functions/.
template <class T> struct VersionDbPtr
{
    static_assert(!std::is_function_v<T>, "an engine function: ENGINE_FUNCTION, with its signature in Code/engine/Functions/");

    explicit VersionDbPtr(const uint32_t aId) noexcept
        : m_pPtr{nullptr}
        , m_id{aId}
    {
    }

    VersionDbPtr() = delete;
    ~VersionDbPtr() = default;
    NO_COPY_MOVE(VersionDbPtr);

    // The engine's object itself wherever a T* is wanted.
    operator T*() const noexcept { return Get(); } // NOLINT(misc-explicit-constructor,google-explicit-constructor)

    T* operator->() const noexcept { return Get(); }

    [[nodiscard]] T* Get() const noexcept { return reinterpret_cast<T*>(GetPtr()); }

    [[nodiscard]] void* GetPtr() const noexcept
    {
        if (m_pPtr == nullptr)
            m_pPtr = VersionDb::Get().FindAddressById(m_id);

        return m_pPtr;
    }

private:
    mutable void* m_pPtr;
    uint32_t m_id;
};

// Engine data (a global, a singleton, code bytes to patch) by Address Library ID. A function is ENGINE_FUNCTION (EngineFunction.h).
#define POINTER_SKYRIMSE(className, variableName, ...)                                                                                     \
    static const VersionDbPtr<className> variableName(__VA_ARGS__)
