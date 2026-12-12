#include "Diagnostics/Folders.h"
#include <ProcAddress.h>
#include "Diagnostics/ReportPaths.h"
#include "Diagnostics/Retention.h"

#include <BuildVersion.h>
#include <PluginPaths.h>

#include <ShlObj.h>

#include <format>
#include <fstream>
#include <sstream>

namespace Diagnostics::Folders
{
namespace
{
std::filesystem::path KnownFolder(const KNOWNFOLDERID& acId) noexcept
{
    PWSTR pPath = nullptr;
    std::filesystem::path path;
    if (SUCCEEDED(SHGetKnownFolderPath(acId, 0, nullptr, &pPath)))
        path = pPath;
    CoTaskMemFree(pPath);
    return path;
}

std::filesystem::path MyGames() noexcept
{
    return KnownFolder(FOLDERID_Documents) / "My Games" / "Skyrim Special Edition";
}

std::string ReadText(const std::filesystem::path& acFile) noexcept
{
    const std::ifstream in(acFile, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}
} // namespace

std::filesystem::path Coop() noexcept
{
    return MyGames() / "SkyrimCoop";
}

std::filesystem::path Reports() noexcept
{
    return Coop() / "reports";
}

ExportSources Sources() noexcept
{
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return {Reports(), PluginPaths::GetDirectory() / "logs", MyGames() / "SKSE", std::filesystem::path(exe).parent_path()};
}

CrashReports::Marks RunMarks() noexcept
{
    return {Coop() / ("run" + PluginPaths::InstanceSuffix()), static_cast<uint32_t>(GetCurrentProcessId())};
}

namespace
{
std::string DesktopPath(const std::filesystem::path& acPath) noexcept
{
    // Wine's own export: the host system's path of a Windows one.
    using TUnixName = char*(__cdecl*)(LPCWSTR);
    const auto pUnixName = ProcAddress<TUnixName>(GetModuleHandleW(L"kernel32.dll"), "wine_get_unix_file_name");
    if (pUnixName)
        if (char* pName = pUnixName(acPath.c_str()))
        {
            std::string name = pName;
            HeapFree(GetProcessHeap(), 0, pName);
            return name;
        }
    return acPath.string();
}

std::string WithNotice(const std::filesystem::path& aPath, std::string_view aNotice)
{
    auto text = DesktopPath(aPath);
    if (!aNotice.empty())
        text.append("\n").append(aNotice);
    return text;
}
} // namespace

std::string ForPlayer(const std::filesystem::path& acPath) noexcept
{
    return WithNotice(acPath, Retention::Notice(acPath / "note.txt"));
}

std::string ForPlayer(const ExportResult& aResult) noexcept
{
    return WithNotice(aResult.zip, aResult.notice);
}

void CopyToClipboard(const std::string& acText) noexcept
{
    const std::wstring cText = std::filesystem::path(acText.substr(0, acText.find('\n'))).wstring();
    if (!OpenClipboard(nullptr))
        return;
    EmptyClipboard();
    if (HGLOBAL hText = GlobalAlloc(GMEM_MOVEABLE, (cText.size() + 1) * sizeof(wchar_t)))
    {
        std::memcpy(GlobalLock(hText), cText.c_str(), (cText.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(hText);
        if (!SetClipboardData(CF_UNICODETEXT, hText))
            GlobalFree(hText);
    }
    CloseClipboard();
}

ExportResult ExportNow(std::string_view aPlayer) noexcept
{
    const auto cMark = Coop() / ("last_export" + PluginPaths::InstanceSuffix());
    std::error_code error;
    // The first export: the last week.
    std::optional<std::filesystem::file_time_type> since = std::filesystem::file_time_type::clock::now() - std::chrono::days(7);
    if (const auto cTime = std::filesystem::last_write_time(cMark, error); !error)
        since = cTime;
    const auto started = std::filesystem::file_time_type::clock::now();
    const auto cFiles = ExportFiles(Sources(), since);
    const std::string cId = NewReportId();
    const auto zip = Coop() / std::format("SkyrimCoop-{}-{}.zip", SafeName(aPlayer), cId);
    const std::string cInfo = std::format("build: {}\nplayer: {}\nexported: {}\nfiles: {}\n\nplugins.txt:\n{}", BuildCommit(), aPlayer, cId,
                                          cFiles.size(), ReadText(KnownFolder(FOLDERID_LocalAppData) / "Skyrim Special Edition" / "plugins.txt"));
    auto result = WriteExport(zip, cFiles, cInfo);
    if (result.empty())
    {
        spdlog::error("Export: could not write {}", zip.string());
        return {};
    }
    // Another game can publish a note while the zip is being written.
    if (Retention::WriteNew(cMark, cId) || Retention::File(cMark))
        std::filesystem::last_write_time(cMark, started, error);
    spdlog::info("Export: {} files into {}", cFiles.size(), zip.string());
    return result;
}
} // namespace Diagnostics::Folders
