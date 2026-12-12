#include <Diagnostics/ReportFiles.h>
#include <Diagnostics/ReportPaths.h>
#include <Diagnostics/Retention.h>
#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <join/Images.h>
#include <join/rules/CoSaveFiles.h>
#include <map>

namespace Diagnostics
{
namespace
{
namespace fs = std::filesystem;

std::string ReadSmall(const fs::path& aFile)
{
    if (!Retention::File(aFile))
        return {};
    std::error_code error;
    const auto size = fs::file_size(aFile, error);
    if (error || size > 128)
        return {};
    std::string text(static_cast<size_t>(size), '\0');
    if (!std::ifstream(aFile, std::ios::binary).read(text.data(), static_cast<std::streamsize>(size)))
        return {};
    return text;
}

// Do not attach a personal save merely because it is newest. The WRLD must be this visit's.
std::optional<std::string> SaveCopy(const ReportFiles& aReport)
{
    if (!aReport.job.host || !Retention::Directory(aReport.saves))
        return {};
    fs::path newest;
    auto latest = fs::file_time_type::min();
    std::error_code error;
    size_t remaining = 4096;
    for (fs::directory_iterator it(aReport.saves, error), end; !error && it != end; it.increment(error))
    {
        if (!remaining)
            return {};
        --remaining;
        const auto& entry = *it;
        if (entry.path().extension() != ".ess" || entry.path().stem().string().starts_with("SkyrimCoop") ||
            !Retention::File(entry.path()))
            continue;
        const auto modified = entry.last_write_time(error);
        if (!error && modified > latest)
        {
            newest = entry.path();
            latest = modified;
        }
    }
    if (error || newest.empty())
        return {};
    if (fs::file_size(newest, error) > SaveTransfer::kMaxSave || error)
        return {};

    const auto coSave = fs::path(newest).replace_extension(".skse");
    if (!Retention::File(coSave))
        return {};
    const auto size = fs::file_size(coSave, error);
    if (error || !size || size > Coop::kMaxCoSaveRecordSize)
        return {};
    std::string bytes(static_cast<size_t>(size), '\0');
    if (!std::ifstream(coSave, std::ios::binary).read(bytes.data(), static_cast<std::streamsize>(size)))
        return {};
    const auto payload = Coop::ReadCoSave(bytes);
    if (!payload)
        return {};
    const auto records = Coop::ReadRecords(*payload);
    if (!records || records->key.world != aReport.job.world || fs::last_write_time(newest, error) != latest || error)
        return {};

    const auto store = aReport.root / "saves";
    if (!Retention::Directory(store, true))
        return {};
    const auto name = StoredSaveName(newest.stem().string(), latest.time_since_epoch().count());
    const auto pair = store / name;
    const auto game = pair / "save.ess";
    const auto saved = pair / "save.skse";
    if (fs::create_directory(pair, error))
    {
        if (!Retention::WriteNew(saved, bytes) || !fs::copy_file(newest, game, error) ||
            fs::last_write_time(newest, error) != latest || error || !Retention::Seal(pair, {game, saved}))
            return {};
    }
    else
    {
        Retention::Paths files;
        if (error || !Retention::Verified(pair, files) || files != Retention::Paths{game, saved})
            return {};
    }
    return "saves/" + name + "/save.ess\n";
}

std::string FormatLog(const std::vector<LogLine>& aLines)
{
    std::string text;
    for (const auto& line : aLines)
    {
        const std::chrono::sys_time<std::chrono::milliseconds> time{std::chrono::milliseconds(line.TimeMs)};
        std::format_to(std::back_inserter(text), "{} {:%H:%M:%S} [{}] {}\n", line.TimeMs, time, line.Level, line.Text);
    }
    return text;
}
} // namespace

std::filesystem::path WritePart(const ReportFiles& aReport)
{
    const auto& job = aReport.job;
    if (!job.part || aReport.root.empty())
        return {};
#ifdef _WIN32
    const auto writer = Retention::LockWriter();
    if (!writer)
        return {};
#endif
    const auto& part = *job.part;
    const auto id = std::format("{:016x}-{:x}-{:x}", static_cast<uint64_t>(job.world), part.tick,
                                static_cast<uint64_t>(part.number));
    const auto folder = PartFolder(aReport.root, id, job.host, job.player);
    std::error_code error;
    const auto group = folder.parent_path();
    if (!Retention::Directory(aReport.root, true))
        return {};
    if (fs::create_directory(group, error) &&
        !Retention::WriteNew(group / Retention::kGroup, group.filename().string()))
        return {};
    if (error || !Retention::Directory(group) || ReadSmall(group / Retention::kGroup) != group.filename().string() ||
        !fs::create_directory(folder, error))
        return {};
    Retention::Paths files;
    const auto write = [&](const char* aName, std::string_view aText) {
        files.push_back(folder / aName);
        return Retention::WriteNew(files.back(), aText);
    };
    if (!write("snapshot.json", aReport.snapshot) || !write("log.txt", FormatLog(aReport.log)) ||
        !write("messages.txt", FormatMessages(aReport.messages)))
        return {};
    if (const auto save = SaveCopy(aReport); save && !write("save.txt", *save))
        return {};
    // Readers discover complete reports by the note.
    const auto note =
        std::format("id: {}\nby: {}\ntext: {}\ngame: {} ({})\nbuild: {}\nunix_ms: {}\nsession_tick: {}\n", id, part.by,
                    part.text, job.player, job.host ? "host" : "guest", aReport.build, aReport.timestamp, part.tick);
    if (!write("note.txt", note))
        return {};
    if (Retention::Seal(folder, std::move(files)))
        Retention::Prune(aReport.root, group);
    return folder;
}
} // namespace Diagnostics

namespace Diagnostics::Retention
{
namespace
{
namespace fs = std::filesystem;

// Never recurse. An incomplete scan cannot prove that a shared save has no remaining readers.
bool Children(const fs::path& aFolder, size_t aLimit, Paths& aChildren)
{
    if (!Directory(aFolder))
        return false;
    std::error_code error;
    for (fs::directory_iterator it(aFolder, error), end; !error && it != end; it.increment(error))
    {
        if (aChildren.size() == aLimit)
            return false;
        aChildren.push_back(it->path());
    }
    return !error;
}

struct Report
{
    fs::path folder;
    Paths parts;
    std::vector<std::string> saves;
    fs::file_time_type newest{fs::file_time_type::min()};
};

bool Complete(Report& aReport, const fs::path& aPart)
{
    Paths files;
    if (!Verified(aPart, files) || !std::ranges::binary_search(files, aPart / "note.txt"))
        return false;
    std::error_code error;
    const auto time = fs::last_write_time(aPart / kMarker, error);
    aReport.newest = std::max(aReport.newest, time);
    aReport.parts.push_back(aPart);
    return !error;
}

bool RemoveLeaf(const fs::path& aFolder)
{
    Paths files;
    if (!Verified(aFolder, files))
        return false;
    if (aFolder.parent_path().filename() == "saves" &&
        files != Paths{aFolder / "save.ess", aFolder / "save.skse"})
        return false;
    std::error_code error;
    for (const auto& file : files)
        if (!fs::remove(file, error))
            return false;
    return fs::remove(aFolder / kMarker, error) && fs::remove(aFolder, error);
}

bool RemoveReport(const Report& aReport)
{
    // Check every part again before touching either half.
    if (aReport.parts.front() != aReport.folder &&
        (!Directory(aReport.folder) || ReadSmall(aReport.folder / kGroup) != aReport.folder.filename().string()))
        return false;
    Paths files;
    for (const auto& part : aReport.parts)
        if (!Verified(part, files))
            return false;
    for (const auto& part : aReport.parts)
        if (!RemoveLeaf(part))
            return false;
    if (aReport.parts.front() == aReport.folder)
        return true; // A crash report is a single leaf.
    std::error_code error;
    return fs::remove(aReport.folder / kGroup, error) && fs::remove(aReport.folder, error);
}
} // namespace

void Prune(const fs::path& aRoot, const fs::path& aCurrent) try
{
    Paths folders;
    if (!Children(aRoot, 512, folders) || folders.size() <= kReports)
        return;

    std::vector<Report> reports;
    std::map<std::string, size_t> references;
    bool known = true;
    size_t remaining = 512;
    for (const auto& folder : folders)
    {
        if (folder == aRoot / "saves" || !Directory(folder))
            continue;
        Report report{folder};
        const auto name = folder.filename().string();
        if (name.ends_with("-crash"))
        {
            if (Complete(report, folder))
                reports.push_back(std::move(report));
            continue;
        }

        // Keep references even in renamed reports or ones whose ownership marker was removed.
        const auto marker = folder / kGroup;
        const auto id = ReadSmall(marker);
        if (id.empty() && (name.size() < 20 || name[16] != '-'))
            continue;
        Paths entries;
        if (!Children(folder, 32, entries))
            return;
        if (entries.size() > remaining)
            return;
        remaining -= entries.size();
        bool owned = id == name;
        for (const auto& entry : entries)
        {
            if (entry == marker)
                continue;
            const auto part = entry.filename().string();
            if ((!part.starts_with("host-") && !part.starts_with("guest-")) || !Directory(entry))
            {
                owned = false;
                continue;
            }
            // A retained report still pins its save even if someone added their own files.
            const auto link = entry / "save.txt";
            std::error_code error;
            if (fs::symlink_status(link, error).type() != fs::file_type::not_found)
            {
                auto save = ReadSmall(link);
                const auto end = save.find_last_not_of(" \t\r\n");
                if (end == std::string::npos)
                    known = false;
                else
                {
                    save.resize(end + 1);
                    ++references[save];
                    report.saves.push_back(std::move(save));
                }
            }
            owned = owned && Complete(report, entry);
        }
        if (owned && !report.parts.empty())
            reports.push_back(std::move(report));
    }
    if (reports.size() <= kReports)
        return;
    std::ranges::sort(reports, [&](const Report& aLeft, const Report& aRight) {
        if ((aLeft.folder == aCurrent) != (aRight.folder == aCurrent))
            return aLeft.folder != aCurrent;
        if (aLeft.newest != aRight.newest)
            return aLeft.newest < aRight.newest;
        return aLeft.folder < aRight.folder;
    });
    for (size_t i = 0; i < reports.size() - kReports; ++i)
    {
        if (!RemoveReport(reports[i]))
            continue;
        for (const auto& save : reports[i].saves)
            --references.at(save);
    }

    // A save.txt is evidence of a reference, never a path to delete. Only collect pairs released
    // by this pass. Old flat files, orphans and unmarked directories belong to someone else.
    Paths pairs;
    if (!known || references.empty() || !Children(aRoot / "saves", 512, pairs))
        return;
    for (const auto& pair : pairs)
    {
        const auto found = references.find("saves/" + pair.filename().string() + "/save.ess");
        if (found != references.end() && !found->second)
            RemoveLeaf(pair);
    }
}
catch (const fs::filesystem_error&)
{
    // An inaccessible or unrepresentable name must not turn a successful report into a failure.
}
} // namespace Diagnostics::Retention
