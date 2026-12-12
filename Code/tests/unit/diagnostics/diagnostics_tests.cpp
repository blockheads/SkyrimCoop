// Bug reports' pieces with no engine (docs/design/bug-reports.md): the log ring, the message trail, names, zips, exports.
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
    CHECK(StoredSaveName("Save 3 - Lydia", 0x1d9f) == "Save_3_-_Lydia-1d9f");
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
        std::string data(cSize, '\0');
        z_stream stream{};
        inflateInit2(&stream, -15);
        stream.next_in = reinterpret_cast<Bytef*>(cZip.data() + cData);
        stream.avail_in = cCompressed;
        stream.next_out = reinterpret_cast<Bytef*>(data.data());
        stream.avail_out = cSize;
        CHECK(inflate(&stream, Z_FINISH) == Z_STREAM_END);
        inflateEnd(&stream);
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

    REQUIRE(WriteExport(folder.Path / "out" / "SkyrimCoop.zip", files, "build: abc\n"));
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
    const fs::file_time_type old = fs::file_time_type::clock::now() - std::chrono::days(2);

    void Save() const
    {
        Coop::WorldSave world;
        world.story = Coop::StoryId{1};
        world.key = {Coop::WorldId{23}, Coop::ActionId{1}};
        const std::string header("SKSE\x01\0\0\0\x10\0\x03\x02\x80\x06\x07\x01\0\0\0\0", 20);
        const auto coSave = Coop::ProjectCoSave(header, Coop::WriteRecords(world));
        REQUIRE(coSave);
        WriteFile(originals / "slot.ess", "ordinary");
        WriteFile(originals / "slot.skse", *coSave);
    }

    fs::path Part(uint64_t aNumber, bool aHost = false) const
    {
        const Coop::ReportNotice problem{Coop::ActionId{aNumber}, "Ada", "door", 500};
        const Coop::ReportJob job{Coop::WorldId{23}, aHost ? "Ada" : "Ria", aHost, problem};
        const auto part = WritePart({job, root, originals, "dev", "{}", 42});
        REQUIRE(fs::exists(part / Retention::kMarker));
        return part;
    }

    fs::path Copy(const fs::path& aPart) const
    {
        std::string path;
        std::ifstream link(aPart / "save.txt");
        REQUIRE(std::getline(link, path));
        REQUIRE(fs::exists(root / path));
        return root / path;
    }

    void Fill(size_t aCount = Retention::kReports) const
    {
        for (size_t i = 0; i < aCount; ++i)
            Part(i + 100);
    }
};
} // namespace

TEST_CASE_METHOD(Reports, "Eviction counts a host and guest together and only frees the last copy", "[diagnostics]")
{
    Save();
    const auto first = Part(1, true);
    const auto guest = Part(1);
    const auto second = Part(2, true);
    const auto game = Copy(first);
    const auto coSave = fs::path(game).replace_extension(".skse");
    REQUIRE(Copy(second) == game);
    REQUIRE(fs::exists(coSave));
    for (const auto& part : {first, guest, second})
        fs::last_write_time(part / Retention::kMarker, old); // Equal times break by report id.
    WriteFile(root / "saves/old.ess", "unmarked");
    Fill(Retention::kReports - 2);
    REQUIRE(fs::exists(first / "note.txt"));
    REQUIRE(fs::exists(guest / "note.txt"));
    Part(3);
    CHECK_FALSE(fs::exists(first.parent_path()));
    CHECK(fs::exists(second / "note.txt"));
    CHECK(fs::exists(game));
    CHECK(fs::exists(coSave));
    Part(4);
    CHECK_FALSE(fs::exists(second.parent_path()));
    CHECK_FALSE(fs::exists(game.parent_path()));
    CHECK(fs::exists(root / "saves/old.ess"));
    CHECK(fs::file_size(originals / "slot.ess") == 8);
    CHECK(fs::file_size(originals / "slot.skse") > 20);
}

TEST_CASE_METHOD(Reports, "The current report survives clock reversal and a late part refreshes the pair",
                 "[diagnostics]")
{
    const auto host = Part(1, true);
    const auto other = Part(2);
    fs::last_write_time(host / Retention::kMarker, old);
    fs::last_write_time(other / Retention::kMarker, old + std::chrono::hours(1));
    Fill(Retention::kReports - 2);
    const auto guest = Part(1);
    Part(3);
    CHECK_FALSE(fs::exists(other));
    CHECK(fs::exists(host));
    CHECK(fs::exists(guest));
    for (const auto& entry : fs::directory_iterator(root))
        for (const auto& part : fs::directory_iterator(entry.path()))
            if (part.is_directory())
                fs::last_write_time(part.path() / Retention::kMarker, old + std::chrono::days(10));
    const auto current = Part(4);
    CHECK(fs::exists(current / "note.txt"));
}

TEST_CASE_METHOD(Reports, "Unowned, incomplete or edited reports protect both parts and shared saves", "[diagnostics]")
{
    Save();
    const auto first = Part(1, true);
    const auto guest = Part(1);
    const auto game = Copy(first);
    const auto second = Part(2, true);
    fs::last_write_time(second / Retention::kMarker, old);
    const auto changed = Part(3);
    const auto incomplete = Part(4);
    const auto unowned = Part(5);
    WriteFile(guest / "my notes.txt", "do not touch");
    WriteFile(changed / "snapshot.json", "edited");
    fs::remove(incomplete / Retention::kMarker);
    fs::remove(unowned.parent_path() / Retention::kGroup);
    Fill();
    CHECK_FALSE(fs::exists(second));
    CHECK(fs::exists(first / "note.txt"));
    CHECK(fs::exists(guest / "my notes.txt"));
    CHECK(fs::exists(game));
    CHECK(fs::file_size(changed / "snapshot.json") == 6);
    CHECK(fs::exists(incomplete / "note.txt"));
    CHECK(fs::exists(unowned / "note.txt"));
}

TEST_CASE_METHOD(Reports, "An edited save pair is never reclaimed or reused", "[diagnostics]")
{
    Save();
    const auto first = Part(1, true);
    const auto game = Copy(first);
    const auto replacement = game.parent_path() / "new";
    WriteFile(replacement, "replaced");
    fs::last_write_time(replacement, fs::last_write_time(game));
    fs::remove(game);
    fs::rename(replacement, game);
    fs::last_write_time(first / Retention::kMarker, old);
    CHECK_FALSE(fs::exists(Part(2, true) / "save.txt"));
    Fill();
    CHECK_FALSE(fs::exists(first));
    CHECK(fs::exists(game));
    CHECK(fs::exists(game.parent_path() / "save.skse"));
}

#ifndef _WIN32
TEST_CASE_METHOD(Reports, "Report writes, pruning and export refuse redirected paths", "[diagnostics]")
{
    Save();
    fs::create_directory(root);
    fs::create_directory_symlink(originals, root / "saves");
    const auto host = Part(1, true);
    CHECK_FALSE(fs::exists(host / "save.txt"));
    const auto guest = Part(1);
    const auto moved = temp.Path / "outside";
    fs::rename(guest, moved);
    fs::create_directory_symlink(moved, guest);
    const auto other = Part(2);
    fs::remove(other / "log.txt");
    fs::create_symlink(originals / "slot.ess", other / "log.txt");
    Fill();
    CHECK(fs::exists(host / "note.txt"));
    CHECK(fs::exists(moved / "note.txt"));
    CHECK(fs::is_symlink(other / "log.txt"));
    CHECK(fs::file_size(originals / "slot.ess") == 8);
    for (const auto& [path, name] : ExportFiles({root}, {}))
    {
        CHECK_FALSE(name.starts_with("reports/saves/"));
        CHECK(path.parent_path() != guest);
        CHECK(path != other / "log.txt");
    }
    const auto link = temp.Path / "redirect";
    fs::create_directory_symlink(root, link);
    CHECK_FALSE(Retention::Directory(link / "nested", true));
    CHECK_FALSE(fs::exists(root / "nested"));
}
#endif

TEST_CASE_METHOD(Reports, "Crash reports join the same cap on the next worker pass", "[diagnostics]")
{
    const ExportSources sources{root, temp.Path / "logs"};
    const CrashReports::Marks last{temp.Path / "run", 100};
    WriteFile(sources.PluginLogs / "tp_client.log", "last run");
    CrashReports::MarkRunning(last);
    const auto crash = CrashReports::CollectLastRun({last.Folder, 200}, sources, "");
    REQUIRE(crash);
    fs::last_write_time(*crash / Retention::kMarker, old);
    Fill();
    CHECK_FALSE(fs::exists(*crash));
    CHECK(fs::exists(sources.PluginLogs / "tp_client.log"));
}

TEST_CASE_METHOD(Reports, "An incomplete directory scan cannot release reports or their save pair", "[diagnostics]")
{
    Save();
    const auto first = Part(1, true);
    const auto game = Copy(first);
    fs::last_write_time(first / Retention::kMarker, old);
    const auto crowded = Part(2);
    for (size_t i = 0; i < 32; ++i)
        WriteFile(crowded.parent_path() / std::to_string(i), "mine");
    Fill();
    CHECK(fs::exists(first / "note.txt"));
    CHECK(fs::exists(game));
    CHECK(fs::exists(crowded.parent_path() / "31"));
}
