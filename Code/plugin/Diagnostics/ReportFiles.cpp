#include <Diagnostics/ReportFiles.h>
#include <Diagnostics/ReportPaths.h>
#include <chrono>
#include <format>
#include <fstream>
#include <join/Images.h>
#include <join/rules/CoSaveFiles.h>

namespace Diagnostics
{
namespace
{
namespace fs = std::filesystem;

bool Write(const fs::path& aPath, std::string_view aText)
{
    std::ofstream file(aPath, std::ios::binary);
    file.write(aText.data(), static_cast<std::streamsize>(aText.size()));
    file.close();
    return file.good();
}

// Do not attach a personal save merely because it is newest. The WRLD must be this visit's.
std::optional<std::string> SaveCopy(const ReportFiles& aReport)
{
    if (!aReport.job.host || aReport.saves.empty())
        return {};
    fs::path newest;
    auto latest = fs::file_time_type::min();
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(aReport.saves, error))
    {
        if (entry.path().extension() != ".ess" || entry.path().stem().string().starts_with("SkyrimCoop") ||
            !fs::is_regular_file(entry.symlink_status(error)))
            continue;
        const auto modified = entry.last_write_time(error);
        if (!error && modified > latest)
        {
            newest = entry.path();
            latest = modified;
        }
    }
    if (newest.empty())
        return {};

    const auto coSave = fs::path(newest).replace_extension(".skse");
    if (!fs::is_regular_file(fs::symlink_status(coSave, error)))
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
    fs::create_directories(store, error);
    if (error)
        return {};
    const auto name = StoredSaveName(newest.stem().string(), latest.time_since_epoch().count());
    const auto game = store / (name + ".ess");
    const auto saved = store / (name + ".skse");
    if (!fs::exists(saved, error) && !Write(saved, bytes))
        return {};
    if (!fs::exists(game, error) && !fs::copy_file(newest, game, error))
        return {};
    if (fs::last_write_time(newest, error) != latest || error)
        return {};
    return "saves/" + name + ".ess\n";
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
    const auto folder = PartFolder(aReport.root, id, job.host, job.player);
    std::error_code error;
    if (!fs::create_directories(folder, error))
        return {};
    if (!Write(folder / "snapshot.json", aReport.snapshot) || !Write(folder / "log.txt", FormatLog(aReport.log)) ||
        !Write(folder / "messages.txt", FormatMessages(aReport.messages)))
        return {};
    if (const auto save = SaveCopy(aReport))
        if (!Write(folder / "save.txt", *save))
            return {};
    // Readers discover complete reports by the note.
    const auto note =
        std::format("id: {}\nby: {}\ntext: {}\ngame: {} ({})\nbuild: {}\nunix_ms: {}\nsession_tick: {}\n", id, part.by,
                    part.text, job.player, job.host ? "host" : "guest", aReport.build, aReport.timestamp, part.tick);
    return Write(folder / "note.txt", note) ? folder : fs::path{};
}
} // namespace Diagnostics
