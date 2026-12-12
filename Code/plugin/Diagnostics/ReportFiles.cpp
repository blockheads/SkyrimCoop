#include <Diagnostics/ReportFiles.h>
#include <Diagnostics/ReportPaths.h>
#include <Diagnostics/Retention.h>
#include <chrono>
#include <format>
#include <fstream>
#include <iterator>
#include <join/Images.h>
#include <join/SaveTransfer.h>
#include <join/rules/CoSaveFiles.h>
#include <set>

namespace Diagnostics
{
namespace
{
namespace fs = std::filesystem;

std::string Read(const fs::path& aFile, size_t aLimit)
{
    if (!Retention::Directory(aFile.parent_path()) || !Retention::File(aFile))
        return {};
    std::error_code error;
    const auto size = fs::file_size(aFile, error);
    if (error || !size || size > aLimit)
        return {};
    std::string bytes(static_cast<size_t>(size), '\0');
    if (!std::ifstream(aFile, std::ios::binary).read(bytes.data(), static_cast<std::streamsize>(size)))
        return {};
    return bytes;
}

std::string SaveName(std::string_view aGame, std::string_view aCoSave)
{
    const auto hash = SaveTransfer::Digest(SaveTransfer::Digest(aGame) + SaveTransfer::Digest(aCoSave));
    std::string name;
    for (const auto byte : hash)
        std::format_to(std::back_inserter(name), "{:02x}", static_cast<unsigned char>(byte));
    return name;
}

std::string_view Attach(const fs::path& aRoot, const fs::path& aPart, const std::string& aGame,
                        const std::string& aCoSave)
{
    using namespace Retention;
    const auto store = aRoot / "saves";
    if (!Directory(store, true))
        return kUnsafe;

    // Count old pair directories, interrupted reservations and legacy flat saves. Never follow an unknown entry.
    std::set<fs::path> used;
    std::error_code error;
    size_t scanned{};
    for (fs::directory_iterator it(store, error), end; !error && it != end; it.increment(error))
    {
        const auto& path = it->path();
        if (++scanned > 64)
            return kUnsafe;
        if (!Directory(path))
        {
            if (!File(path))
                return kUnsafe;
            if (path.extension() != ".ess")
                continue;
        }
        used.insert(path);
    }
    if (error)
        return kUnsafe;

    const auto name = SaveName(aGame, aCoSave);
    const auto link = [&](const fs::path& pair) {
        const auto path = std::format("saves/{}/{}.ess\n", pair.filename().string(), name);
        return WriteNew(aPart / "save.txt", path) ? std::string_view{} : kUnsafe;
    };
    fs::path vacant;
    for (size_t slot = 1; slot <= kSaveLimit; ++slot)
    {
        const auto pair = store / std::to_string(slot);
        if (!used.contains(pair))
        {
            if (vacant.empty())
                vacant = pair;
            continue;
        }
        if (!Directory(pair))
            return kUnsafe;
        const auto game = pair / (name + ".ess");
        if (fs::symlink_status(game, error).type() == fs::file_type::not_found)
            continue;
        // A hash in a filename cannot vouch for an edited or interrupted pair.
        if (Read(pair / (name + ".skse"), aCoSave.size()) != aCoSave || Read(game, aGame.size()) != aGame)
            return kUnsafe;
        return link(pair);
    }
    if (used.size() >= kSaveLimit)
        return kFull;

    // Two games seeing the same free slot contend for one directory. Only the creator writes into it.
    if (!fs::create_directory(vacant, error) || !WriteNew(vacant / (name + ".skse"), aCoSave) ||
        !WriteNew(vacant / (name + ".ess"), aGame))
        return kUnsafe;
    return link(vacant);
}

// Only the newest ordinary save can qualify, and its WRLD must belong to this visit.
std::string_view SaveCopy(const ReportFiles& aReport, const fs::path& aPart) try
{
    using namespace Retention;
    if (!aReport.job.host || aReport.saves.empty())
        return {};
    if (!Directory(aReport.saves))
        return kUnsafe;
    fs::path newest;
    auto latest = fs::file_time_type::min();
    std::error_code error;
    size_t scanned{};
    for (fs::directory_iterator it(aReport.saves, error), end; !error && it != end; it.increment(error))
    {
        if (++scanned > 4096)
            return kUnsafe;
        const auto& path = it->path();
        if (path.extension() != ".ess" || path.stem().string().starts_with("SkyrimCoop"))
            continue;
        if (!File(path))
            return kUnsafe;
        const auto modified = it->last_write_time(error);
        if (error)
            return kUnsafe;
        if (modified > latest)
        {
            newest = path;
            latest = modified;
        }
    }
    if (error)
        return kUnsafe;
    if (newest.empty())
        return {};

    const auto sidecar = fs::path(newest).replace_extension(".skse");
    if (!File(sidecar))
        return {};
    const auto paired = fs::last_write_time(sidecar, error);
    if (error)
        return kUnsafe;
    const auto coSave = Read(sidecar, Coop::kMaxCoSaveRecordSize);
    const auto payload = Coop::ReadCoSave(coSave);
    if (!payload)
        return {};
    if (const auto records = Coop::ReadRecords(*payload); !records || records->key.world != aReport.job.world)
        return {};
    const auto game = Read(newest, SaveTransfer::kMaxSave);
    if (game.empty() || fs::last_write_time(newest, error) != latest || error ||
        fs::last_write_time(sidecar, error) != paired || error)
        return kUnsafe;
    return Attach(aReport.root, aPart, game, coSave);
}
catch (const fs::filesystem_error&)
{
    return Retention::kUnsafe;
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
    const auto& part = *job.part;
    const auto id = std::format("{:016x}-{:x}-{:x}", static_cast<uint64_t>(job.world), part.tick,
                                static_cast<uint64_t>(part.number));
    auto folder = PartFolder(aReport.root, id, job.host, job.player);
    std::error_code error;
    if (!Retention::Directory(folder.parent_path(), true) || !fs::create_directory(folder, error))
        return {};
    if (!Retention::WriteNew(folder / "snapshot.json", aReport.snapshot) ||
        !Retention::WriteNew(folder / "log.txt", FormatLog(aReport.log)) ||
        !Retention::WriteNew(folder / "messages.txt", FormatMessages(aReport.messages)))
        return {};

    // Publish the note last. An optional attachment cannot cost the player the rest of the report.
    const auto warning = SaveCopy(aReport, folder);
    const auto note = std::format("{}{}id: {}\nby: {}\ntext: {}\ngame: {} ({})\nbuild: {}\nunix_ms: {}\nsession_tick: {}\n",
                                  warning, warning.empty() ? "" : "\n", id, part.by, part.text, job.player,
                                  job.host ? "host" : "guest", aReport.build, aReport.timestamp, part.tick);
    if (!Retention::WriteNew(folder / "note.txt", note))
        return {};
    return folder;
}
} // namespace Diagnostics
