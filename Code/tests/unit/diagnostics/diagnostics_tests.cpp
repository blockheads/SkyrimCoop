// Bug reports' pieces with no engine (Code/plugin/Diagnostics/README.md): the log ring, the message trail, names, zips, exports.
#include <catch2/catch.hpp>

#include <Diagnostics/CrashReports.h>
#include <Diagnostics/Export.h>
#include <Diagnostics/LogRing.h>
#include <Diagnostics/MessageTrail.h>
#include <Diagnostics/Perf.h>
#include <Diagnostics/ReportFiles.h>
#include <Diagnostics/ReportPaths.h>
#include <Diagnostics/Retention.h>
#include <Diagnostics/Zip.h>
#include <NoCopyMove.h>
#include <join/Images.h>
#include <join/rules/CoSaveFiles.h>

#include <zlib.h>

#include <algorithm>
#include <fstream>
#include <future>
#include <map>
#include <random>

using namespace Diagnostics;

TEST_CASE("The log ring keeps the newest lines, by count and by age", "[diagnostics]")
{
    LogRing ring(3, 1000);
    for (int i = 0; i < 5; ++i)
        ring.Add({0, i, "info", std::to_string(i)});
    auto lines = ring.Since(0);
    REQUIRE(lines.size() == 3);
    CHECK(lines.front().Text == "2");
    CHECK(lines.back().Seq == 4);
    CHECK(ring.Next() == 5);
    CHECK(ring.Since(4).size() == 1);

    ring.Add({0, 2000, "warning", "late"});
    lines = ring.Since(0);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].Text == "late");
}

TEST_CASE("The message trail keeps the newest messages and writes one line each", "[diagnostics]")
{
    MessageTrail trail(2, 60000);
    trail.Add({1, 10, MessageWay::Sent, "BugReportRequest", 0, 20});
    trail.Add({2, 11, MessageWay::Received, "NotifyBugReport", 0, 40});
    trail.Add({3, 12, MessageWay::HostOut, "NotifyBugReport", 0x2a, 40});
    const auto cAll = trail.Since();
    REQUIRE(cAll.size() == 2);
    CHECK(cAll[0].TimeMs == 2);
    CHECK(FormatMessages(cAll) == "2 t=11 R NotifyBugReport peer=0 40B network\n3 t=12 O NotifyBugReport peer=2a 40B network\n");
}

TEST_CASE("The network rate counts both directions inside the window and excludes local delivery", "[diagnostics][perf]")
{
    MessageTrail trail(20, 60000);
    trail.Add({99, 0, MessageWay::HostOut, "Old", 1, 4096});
    trail.Add({100, 0, MessageWay::HostIn, "Request", 1, 24});
    trail.Add({101, 0, MessageWay::HostOut, "Notify", 1, 1000});
    trail.Add({102, 0, MessageWay::HostOut, "Notify", 2, 1000});
    trail.Add({103, 0, MessageWay::HostOut, "Notify", 0, 1000, 0, true});
    const auto sample = trail.NetworkUsage(103, 4);
    CHECK(sample.Bytes == 2024);
    CHECK(sample.Milliseconds == 4);
    CHECK(trail.NetworkUsage(103, 1).Bytes == 0);
    CHECK(trail.NetworkUsage(104, 1).Bytes == 0);
}

TEST_CASE("A full message trail reports only the complete part of a rate window", "[diagnostics][perf]")
{
    MessageTrail trail(2, 60000);
    trail.Add({100, 0, MessageWay::HostIn, "Request", 1, 3});
    trail.Add({100, 0, MessageWay::HostIn, "Request", 1, 5});
    trail.Add({100, 0, MessageWay::HostIn, "Request", 1, 7});
    CHECK(trail.NetworkUsage(100, 100).Milliseconds == 0);

    trail.Add({101, 0, MessageWay::HostOut, "Notify", 1, 11});
    const auto clipped = trail.NetworkUsage(110, 100);
    CHECK(clipped.Milliseconds == 10);
    CHECK(clipped.Bytes == 11);
    CHECK(trail.NetworkUsage(500, 100).Milliseconds == 100);
}

TEST_CASE("Report ids and folders are file names", "[diagnostics]")
{
    std::tm local{};
    local.tm_year = 126;
    local.tm_mon = 9;
    local.tm_mday = 29;
    local.tm_hour = 22;
    local.tm_min = 14;
    CHECK(ReportId(local, 0x1a3f) == "2026-10-29-2214-a3f");
    CHECK(SafeName("Ulfric Storm/cloak") == "Ulfric_Storm_cloak");
    CHECK(SafeName("..") == "player");
    CHECK(SafeName("") == "player");
    CHECK(PartFolder("reports", "2026-10-29-2214-a3f", true, "Lydia") == std::filesystem::path("reports/2026-10-29-2214-a3f/host-Lydia"));
    CHECK(PartFolder("reports", "../x", false, "") == std::filesystem::path("reports/___x/guest-player"));
}

namespace
{
// A fresh folder under the system's temp folder, removed after the test.
struct TempFolder
{
    TempFolder()
        : Path(std::filesystem::temp_directory_path() / ("coop-diagnostics-" + std::to_string(std::random_device{}())))
    {
        REQUIRE(std::filesystem::create_directory(Path));
    }
    ~TempFolder() { std::filesystem::remove_all(Path); }
    NO_COPY_MOVE(TempFolder);
    std::filesystem::path Path;
};

void WriteFile(const std::filesystem::path& acPath, const std::string& acText)
{
    std::filesystem::create_directories(acPath.parent_path());
    std::ofstream(acPath, std::ios::binary) << acText;
}

// Each entry of a zip (names and inflated data), read through its central directory.
std::map<std::string, std::string> ReadZip(const std::filesystem::path& acZip)
{
    std::ifstream in(acZip, std::ios::binary);
    std::string cZip((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto u16 = [&](size_t i) { return uint32_t(uint8_t(cZip[i])) | uint32_t(uint8_t(cZip[i + 1])) << 8; };
    const auto u32 = [&](size_t i) { return u16(i) | u16(i + 2) << 16; };
    const size_t cEnd = cZip.size() - 22;
    REQUIRE(u32(cEnd) == 0x06054b50);
    std::map<std::string, std::string> entries;
    size_t at = u32(cEnd + 16);
    for (uint32_t i = 0; i < u16(cEnd + 10); ++i)
    {
        REQUIRE(u32(at) == 0x02014b50);
        const uint32_t cCompressed = u32(at + 20), cSize = u32(at + 24), cNameLength = u16(at + 28), cOffset = u32(at + 42);
        const std::string cName = cZip.substr(at + 46, cNameLength);
        const size_t cData = cOffset + 30 + u16(cOffset + 26) + u16(cOffset + 28);
        std::string data(std::max(cSize, 1u), '\0');
        z_stream stream{};
        inflateInit2(&stream, -15);
        stream.next_in = reinterpret_cast<Bytef*>(cZip.data() + cData);
        stream.avail_in = cCompressed;
        stream.next_out = reinterpret_cast<Bytef*>(data.data());
        stream.avail_out = static_cast<uInt>(data.size());
        CHECK(inflate(&stream, Z_FINISH) == Z_STREAM_END);
        inflateEnd(&stream);
        data.resize(cSize);
        entries[cName] = data;
        at += 46 + cNameLength + u16(at + 30) + u16(at + 32);
    }
    return entries;
}
} // namespace

TEST_CASE("A zip holds each file as written", "[diagnostics]")
{
    const TempFolder folder;
    WriteFile(folder.Path / "log.txt", std::string(10000, 'x') + "end");
    ZipWriter zip(folder.Path / "out.zip");
    REQUIRE(zip.IsOpen());
    CHECK(zip.AddBytes("info.txt", "build: abc\n"));
    CHECK(zip.AddFile("logs/log.txt", folder.Path / "log.txt"));
    CHECK(zip.Finish());
    const auto cEntries = ReadZip(folder.Path / "out.zip");
    REQUIRE(cEntries.size() == 2);
    CHECK(cEntries.at("info.txt") == "build: abc\n");
    CHECK(cEntries.at("logs/log.txt") == std::string(10000, 'x') + "end");
}

TEST_CASE("An export takes the reports, logs, crash logs and dumps changed since the last", "[diagnostics]")
{
    const TempFolder folder;
    const ExportSources cSources{folder.Path / "reports", folder.Path / "logs", folder.Path / "SKSE", folder.Path / "game"};
    WriteFile(cSources.Reports / "old" / "host-Lydia" / "note.txt", "old");
    WriteFile(cSources.PluginLogs / "tp_client.1.log", "rotated");
    const auto cSince = std::filesystem::last_write_time(cSources.PluginLogs / "tp_client.1.log");
    const auto cLater = cSince + std::chrono::seconds(5);
    for (const auto& [cPath, cText] : std::vector<std::pair<std::filesystem::path, std::string>>{
             {cSources.Reports / "2026-10-29-2214-a3f" / "guest-Ulfric" / "log.txt", "log"},
             {cSources.PluginLogs / "tp_client.log", "now"},
             {cSources.PluginLogs / "other.log", "not ours"},
             {cSources.CrashLogs / "crash-2026-10-29.log", "crash"},
             {cSources.Dumps / "crash_UTC_2026.dmp", "dump"},
             {cSources.Dumps / "SkyrimSE.exe", "game"}})
    {
        WriteFile(cPath, cText);
        std::filesystem::last_write_time(cPath, cLater);
    }

    const auto files = ExportFiles(cSources, cSince);
    std::vector<std::string> names;
    names.reserve(files.size());
    for (const auto& cFile : files)
        names.push_back(cFile.second);
    std::sort(names.begin(), names.end());
    CHECK(names == std::vector<std::string>{"crash/crash-2026-10-29.log", "crash/crash_UTC_2026.dmp", "logs/tp_client.log",
                                            "reports/2026-10-29-2214-a3f/guest-Ulfric/log.txt"});
    CHECK(ExportFiles(cSources, std::nullopt).size() == 6);

    const auto result = WriteExport(folder.Path / "out" / "SkyrimCoop.zip", files, "build: abc\n");
    REQUIRE_FALSE(result.empty());
    CHECK(result.notice.empty());
    CHECK(WriteExport(result.zip, files, "overwrite").empty());
    const auto cEntries = ReadZip(folder.Path / "out" / "SkyrimCoop.zip");
    CHECK(cEntries.size() == 5);
    CHECK(cEntries.at("info.txt") == "build: abc\n");
    CHECK(cEntries.at("crash/crash-2026-10-29.log") == "crash");
}

TEST_CASE("A run without a clean exit, or with a crash log or dump after it started, becomes a report at the next start", "[diagnostics]")
{
    const TempFolder folder;
    const ExportSources cSources{folder.Path / "reports", folder.Path / "logs", folder.Path / "SKSE", folder.Path / "game"};
    const CrashReports::Marks cLast{folder.Path / "run", 100};
    const CrashReports::Marks cNext{folder.Path / "run", 200};
    WriteFile(cSources.PluginLogs / "tp_client.log", "last run");
    WriteFile(cSources.PluginLogs / "tp_client-client.log", "the other game's");

    SECTION("no run before: nothing")
    CHECK_FALSE(CrashReports::CollectLastRun(cNext, cSources, ""));

    SECTION("a clean exit: nothing; the same process (a hot reload): nothing")
    {
        CrashReports::MarkRunning(cLast);
        CHECK_FALSE(CrashReports::LastRunEndedBadly(cLast, cSources));
        CrashReports::MarkCleanExit(cLast);
        CHECK_FALSE(CrashReports::LastRunEndedBadly(cNext, cSources));
    }

    SECTION("no clean exit: its logs, no crash log")
    {
        CrashReports::MarkRunning(cLast);
        const auto cReport = CrashReports::CollectLastRun(cNext, cSources, "");
        REQUIRE(cReport);
        CHECK(std::filesystem::exists(*cReport / "tp_client.log"));
        CHECK_FALSE(std::filesystem::exists(*cReport / "tp_client-client.log"));
        std::ifstream note(*cReport / "note.txt");
        const std::string cNote((std::istreambuf_iterator<char>(note)), std::istreambuf_iterator<char>());
        CHECK(cNote.starts_with("kind: ended"));
    }

    SECTION("a crash log after a clean exit's mark (the crash handler exits): its crash log too")
    {
        CrashReports::MarkRunning(cLast);
        CrashReports::MarkCleanExit(cLast);
        const auto cStarted = std::filesystem::last_write_time(cLast.Folder / "last_run");
        WriteFile(cSources.CrashLogs / "crash-1.log", "access violation");
        std::filesystem::last_write_time(cSources.CrashLogs / "crash-1.log", cStarted + std::chrono::seconds(5));
        const auto cReport = CrashReports::CollectLastRun(cNext, cSources, "");
        REQUIRE(cReport);
        CHECK(std::filesystem::exists(*cReport / "crash-1.log"));
    }

    SECTION("our dump after it started (no CrashLoggerSSE): a crash, the dump named")
    {
        CrashReports::MarkRunning(cLast);
        const auto cStarted = std::filesystem::last_write_time(cLast.Folder / "last_run");
        WriteFile(cSources.Dumps / "crash_UTC_2026-11-26_07-36-25.dmp", "dump");
        std::filesystem::last_write_time(cSources.Dumps / "crash_UTC_2026-11-26_07-36-25.dmp", cStarted + std::chrono::seconds(5));
        const auto cReport = CrashReports::CollectLastRun(cNext, cSources, "");
        REQUIRE(cReport);
        std::ifstream note(*cReport / "note.txt");
        const std::string cNote((std::istreambuf_iterator<char>(note)), std::istreambuf_iterator<char>());
        CHECK(cNote.starts_with("kind: crash\n"));
        CHECK(cNote.find("dump: crash_UTC_2026-11-26_07-36-25.dmp") != std::string::npos);
    }
}

TEST_CASE("Frame times: percentiles over the last window, our update's share beside them", "[diagnostics][perf]")
{
    FrameTimes times(8);
    CHECK(times.Last(60000).Frames == 0);
    // 16 ms frames, then one 200 ms hitch; the ring keeps the newest eight.
    for (int i = 0; i < 10; ++i)
        times.Add(int64_t{i} * 16, 16.f, 2.f);
    times.Add(400, 200.f, 50.f);

    const auto cAll = times.Last(60000);
    CHECK(cAll.Frames == 8);
    CHECK(cAll.FrameP50 == 16.f);
    CHECK(cAll.FrameMax == 200.f);
    CHECK(cAll.FrameP99 == 200.f);
    CHECK(cAll.UpdateP50 == 2.f);
    CHECK(cAll.UpdateMax == 50.f);
    CHECK(cAll.Seconds == Approx(0.4 - 0.048));

    // Only the frames that ended within the window of the newest.
    const auto cRecent = times.Last(300);
    CHECK(cRecent.Frames == 4);
    CHECK(cRecent.FrameP50 == 16.f);
    CHECK(cRecent.TotalFrames == 11);
    CHECK(cRecent.TotalStalls == 1);
    times.Add(700, 100.f, 1.f);
    const auto tail = times.Last(10);
    CHECK(tail.FrameMax == 100.f);
    CHECK(tail.TotalStalls == 1);
    CHECK(tail.TotalFrames == 12);
}

TEST_CASE("Traffic: messages by name and way since a time, the most bytes first", "[diagnostics][perf]")
{
    // Two copies of one name's text: rows go by the text, not the pointer.
    static const char cMove[] = "ClientReferencesMoveRequest";
    static const char cMoveAgain[] = "ClientReferencesMoveRequest";
    const std::vector<MessageEntry> cEntries = {
        {100, 0, MessageWay::Sent, cMove, 0, 40},
        {200, 0, MessageWay::Sent, cMoveAgain, 0, 60},
        {200, 0, MessageWay::Received, cMove, 0, 500},
        {300, 0, MessageWay::Sent, "ChatRequest", 0, 10},
        {50, 0, MessageWay::Sent, "TooOld", 0, 9999},
    };
    const auto cRows = Traffic(cEntries, 100);
    REQUIRE(cRows.size() == 3);
    CHECK(cRows[0].Way == MessageWay::Received);
    CHECK(cRows[0].Bytes == 500);
    CHECK(std::string(cRows[1].Name) == "ClientReferencesMoveRequest");
    CHECK(cRows[1].Count == 2);
    CHECK(cRows[1].Bytes == 100);
    CHECK(std::string(cRows[2].Name) == "ChatRequest");
}

TEST_CASE("Traffic keeps each game's connection separate and identifies in-process copies", "[diagnostics][perf]")
{
    const std::vector<Diagnostics::MessageEntry> entries{
        {100, 0, Diagnostics::MessageWay::HostOut, "Move", 0x100000001ULL, 40},
        {110, 0, Diagnostics::MessageWay::HostOut, "Move", 0x200000001ULL, 60},
        {120, 0, Diagnostics::MessageWay::HostOut, "Move", 1, 1000, 0, true},
        {130, 0, Diagnostics::MessageWay::HostOut, "Move", 0x100000001ULL, 50},
    };
    const auto rows = Diagnostics::Traffic(entries, 100);
    REQUIRE(rows.size() == 3);
    CHECK(rows[0].Local);
    CHECK(rows[0].Bytes == 1000);
    CHECK_FALSE(rows[1].Local);
    CHECK(rows[1].Peer == 0x100000001ULL);
    CHECK(rows[1].Bytes == 90);
    CHECK(rows[1].Count == 2);
    CHECK(rows[2].Peer == 0x200000001ULL);
    CHECK(rows[2].Bytes == 60);
}

namespace
{
namespace fs = std::filesystem;

struct Reports
{
    TempFolder temp;
    const fs::path root = temp.Path / "reports";
    const fs::path originals = temp.Path / "originals";

    void Save(std::string_view aGame = "ordinary", uint64_t aAction = 1) const
    {
        Coop::WorldSave world;
        world.story = Coop::StoryId{1};
        world.key = {Coop::WorldId{23}, Coop::ActionId{aAction}};
        const std::string header("SKSE\x01\0\0\0\x10\0\x03\x02\x80\x06\x07\x01\0\0\0\0", 20);
        const auto coSave = Coop::ProjectCoSave(header, Coop::WriteRecords(world));
        REQUIRE(coSave);
        WriteFile(originals / "slot.ess", std::string(aGame));
        WriteFile(originals / "slot.skse", *coSave);
    }

    [[nodiscard]] fs::path Part(uint64_t aNumber, bool aHost = true) const
    {
        const Coop::ReportNotice problem{Coop::ActionId{aNumber}, "Ada", "door", 500};
        const Coop::ReportJob job{Coop::WorldId{23}, aHost ? "Ada" : "Ria", aHost, problem};
        const auto part = WritePart({job, root, originals, "dev", "{}", 42});
        REQUIRE_FALSE(part.empty());
        for (const auto* name : {"note.txt", "snapshot.json", "messages.txt", "log.txt"})
            REQUIRE(fs::is_regular_file(part / name));
        return part;
    }

    [[nodiscard]] fs::path Copy(const fs::path& aPart) const
    {
        std::string path;
        std::ifstream link(aPart / "save.txt");
        REQUIRE(std::getline(link, path));
        REQUIRE(fs::exists(root / path));
        REQUIRE(fs::exists(fs::path(root / path).replace_extension(".skse")));
        return root / path;
    }
};
} // namespace

TEST_CASE_METHOD(Reports, "Sixteen distinct saves leave room for more reports, crash logs and identical saves",
                 "[diagnostics][bug_report]")
{
    Save();
    const auto first = Part(1);
    const auto copy = Copy(first);
    const auto timestamp = fs::last_write_time(originals / "slot.ess");
    const auto guest = Part(1, false);
    CHECK(guest.parent_path() == first.parent_path());
    CHECK_FALSE(fs::exists(guest / "save.txt"));
    WriteFile(guest / "my notes.txt", "keep");
    for (uint64_t i = 2; i <= 16; ++i)
    {
        // Even with the same name and timestamp, either half can change.
        Save(i == 2 ? "changed" : "ordinary", i == 2 ? 1 : i);
        fs::last_write_time(originals / "slot.ess", timestamp);
        REQUIRE(Copy(Part(i)) != copy);
    }
    Save("seventeenth");
    const auto full = Part(17);
    CHECK_FALSE(fs::exists(full / "save.txt"));
    CHECK(Retention::Notice(full / "note.txt") == Retention::kFull);
    Save();
    REQUIRE(Copy(Part(18)) == copy);
    CHECK(std::distance(fs::directory_iterator(root / "saves"), fs::directory_iterator{}) == 16);
    CHECK(fs::exists(first / "note.txt"));
    CHECK(fs::exists(guest / "my notes.txt"));
    CHECK(fs::file_size(originals / "slot.ess") == 8);

    const ExportSources sources{root, temp.Path / "logs"};
    const CrashReports::Marks last{temp.Path / "run", 100};
    WriteFile(sources.PluginLogs / "tp_client.log", "last run");
    CrashReports::MarkRunning(last);
    const auto crash = CrashReports::CollectLastRun({last.Folder, 200}, sources, "");
    REQUIRE(crash);
    REQUIRE(fs::exists(*crash / "tp_client.log"));
    const auto files = ExportFiles(sources, {});
    const auto result = WriteExport(temp.Path / "out.zip", files, "dev");
    REQUIRE_FALSE(result.empty());
    CHECK(result.notice == Retention::kFull);
    const auto entries = ReadZip(result.zip);
    CHECK(entries.at("info.txt").find(Retention::kFull) != std::string::npos);
    CHECK(entries.contains("reports/" + full.lexically_relative(root).generic_string() + "/note.txt"));
    CHECK(fs::exists(*crash / "note.txt"));
    CHECK(fs::exists(copy));
}

TEST_CASE_METHOD(Reports, "Two games sharing the last slot can both publish a report", "[diagnostics][bug_report]")
{
    Save();
    const auto store = root / "saves";
    for (unsigned i = 1; i <= 15; ++i)
        WriteFile(store / std::to_string(i) / "save.ess", "old");

    const auto other = temp.Path / "other";
    WriteFile(other / "slot.ess", "different");
    fs::copy_file(originals / "slot.skse", other / "slot.skse");
    const Coop::ReportNotice problem{Coop::ActionId{1}, "Ada", "door", 500};
    const Coop::ReportJob job{Coop::WorldId{23}, "Ben", true, problem};
    auto second = std::async(std::launch::async, [&] { return WritePart({job, root, other, "dev", "{}", 42}); });
    const auto first = Part(1);
    const auto next = second.get();
    REQUIRE_FALSE(next.empty());
    CHECK(fs::exists(next / "note.txt"));
    CHECK(fs::exists(first / "save.txt") != fs::exists(next / "save.txt"));
    CHECK(std::distance(fs::directory_iterator(store), fs::directory_iterator{}) == 16);
}

TEST_CASE_METHOD(Reports, "An incremental export includes a reused pair once, even after an earlier export",
                 "[diagnostics][bug_report]")
{
    Save();
    const auto first = Part(1);
    const auto game = Copy(first);
    const auto since = fs::file_time_type::clock::now() - std::chrono::hours(1);
    for (const auto& entry : fs::directory_iterator(game.parent_path()))
        fs::last_write_time(entry, since - std::chrono::hours(1));
    for (const auto id : {2u, 3u})
    {
        const auto reused = Part(id);
        CHECK(Copy(reused) == game);
        // The earlier export started after save.txt but before note.txt published this part.
        fs::last_write_time(reused / "save.txt", since - std::chrono::seconds(1));
    }
    for (const auto& entry : fs::directory_iterator(first))
        fs::last_write_time(entry, since - std::chrono::hours(1));
    const auto files = ExportFiles({root}, since);
    const auto result = WriteExport(temp.Path / "out.zip", files, "dev");
    REQUIRE_FALSE(result.empty());
    CHECK(result.notice.empty());
    CHECK(std::ranges::count(files, game, &ExportFile::first) == 1);
    CHECK(std::ranges::count(files, fs::path(game).replace_extension(".skse"), &ExportFile::first) == 1);
}

TEST_CASE_METHOD(Reports, "Old pairs and interrupted reservations consume space without cleanup",
                 "[diagnostics][bug_report]")
{
    Save();
    const auto store = root / "saves";
    WriteFile(store / "old.ess", "old flat save");
    WriteFile(store / "old.skse", "matching co-save");
    WriteFile(store / "previous/save.ess", "previous version");
    for (unsigned i = 1; i <= 14; ++i)
        fs::create_directory(store / std::to_string(i));
    const auto part = Part(1);
    CHECK_FALSE(fs::exists(part / "save.txt"));
    CHECK(Retention::Notice(part / "note.txt") == Retention::kFull);
    CHECK(fs::exists(store / "old.ess"));
    CHECK(fs::exists(store / "previous/save.ess"));
    CHECK(fs::is_empty(store / "1"));
}

TEST_CASE_METHOD(Reports, "A scan over budget skips the save and keeps the small report", "[diagnostics][bug_report]")
{
    Save();
    const auto store = root / "saves";
    for (unsigned i = 0; i < 65; ++i)
        WriteFile(store / (std::to_string(i) + ".txt"), "keep");
    const auto part = Part(1);
    CHECK_FALSE(fs::exists(part / "save.txt"));
    CHECK(Retention::Notice(part / "note.txt") == Retention::kUnsafe);
    CHECK(std::distance(fs::directory_iterator(store), fs::directory_iterator{}) == 65);
}

TEST_CASE_METHOD(Reports, "A replaced attachment cannot be reused by name, size or timestamp",
                 "[diagnostics][bug_report]")
{
    Save();
    const auto game = Copy(Part(1));
    const auto originalTime = fs::last_write_time(game);
    WriteFile(game, "replaced");
    fs::last_write_time(game, originalTime);
    const auto part = Part(2);
    CHECK_FALSE(fs::exists(part / "save.txt"));
    CHECK(Retention::Notice(part / "note.txt") == Retention::kUnsafe);
    CHECK(fs::file_size(game) == 8);
}

#ifndef _WIN32
TEST_CASE_METHOD(Reports, "An unsafe save store still allows small reports and refuses redirected exports",
                 "[diagnostics][bug_report]")
{
    Save();
    fs::create_directory(root);
    SECTION("The save folder redirects elsewhere")
    {
        fs::create_directory_symlink(originals, root / "saves");
    }
    SECTION("A child redirects elsewhere")
    {
        fs::create_directory(root / "saves");
        fs::create_directory_symlink(originals, root / "saves/1");
    }
    const auto host = Part(1);
    CHECK_FALSE(fs::exists(host / "save.txt"));
    CHECK(Retention::Notice(host / "note.txt") == Retention::kUnsafe);
    const auto guest = Part(1, false);
    const auto moved = temp.Path / "outside";
    fs::rename(guest, moved);
    fs::create_directory_symlink(moved, guest);
    fs::create_symlink(originals / "slot.ess", host / "link.txt");
    fs::create_hard_link(originals / "slot.ess", host / "hard.txt");
    CHECK_FALSE(Retention::WriteNew(host / "link.txt", "replace"));
    CHECK_FALSE(Retention::WriteNew(host / "hard.txt", "replace"));
    CHECK(WriteExport(host / "link.txt", {}, "overwrite").empty());
    CHECK(fs::file_size(originals / "slot.ess") == 8);
    const auto files = ExportFiles({root}, {});
    const auto result = WriteExport(temp.Path / "out.zip", files, "dev");
    REQUIRE_FALSE(result.empty());
    CHECK(result.notice == Retention::kUnsafe);
    for (const auto& [path, name] : files)
    {
        CHECK_FALSE(name.starts_with("reports/saves/"));
        CHECK(path.parent_path() != guest);
        CHECK(path != host / "link.txt");
        CHECK(path != host / "hard.txt");
    }
    const auto link = temp.Path / "redirect";
    fs::create_directory_symlink(root, link);
    CHECK_FALSE(Retention::Directory(link / "nested", true));
    CHECK_FALSE(fs::exists(root / "nested"));
}
#endif
