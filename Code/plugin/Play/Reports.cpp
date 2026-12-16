#include <BuildVersion.h>
#include <CallSites.h>
#include <Diagnostics/Folders.h>
#include <Diagnostics/Perf.h>
#include <Diagnostics/ReportFiles.h>
#include <Diagnostics/Snapshot.h>
#include <Play/Runtime.h>
#include <Opcodes.h>
#include <Play/Reports.h>
#include <Wire/Archive.h>
#include <adapters/Saves/Profile.h>
#include <chrono>
#include <format>
#include <game/NetworkGame.h>
#include <nlohmann/json.hpp>

namespace Coop::Runtime
{
namespace
{
int64_t Now()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

// Keep the last ordered reports alongside the actual native observations. Only owned bytes cross to the writer.
std::string Snapshot(Game& aGame)
{
    using Json = nlohmann::json;
    const auto view = aGame.Actors().Status();
    Json actors = Json::array();
    if (view)
        for (const auto& [id, row] : view->actors)
        {
            const auto& actor = row.record.actor;
            actors.push_back({{"subject", static_cast<uint64_t>(id)},
                              {"owner", static_cast<uint32_t>(row.record.owner)},
                              {"life", static_cast<uint32_t>(actor.body.life)},
                              {"name", actor.looks.name},
                              {"ready", row.ready},
                              {"copy", row.binding ? row.binding->form : 0},
                              {"health", actor.state.health.current},
                              {"dead", actor.state.dead},
                              {"drawn", actor.state.drawn},
                              {"sneaking", actor.state.sneaking}});
        }
    const auto waits = aGame.Actors().Waiting();
    const auto timing = Diagnostics::Frames().Last(60000);
    Json data{{"build", BuildCommit()},           {"session", static_cast<uint64_t>(aGame.World())},
              {"actors", std::move(actors)},      {"copy_timeouts", waits.timeouts},
              {"frame_p50_ms", timing.FrameP50},  {"frame_p95_ms", timing.FrameP95},
              {"update_p95_ms", timing.UpdateP95}};
    auto world = Ready() ? Diagnostics::WorldSnapshot(view.get()) : Json::object();
    const auto player = world.find("20");
    data["player"] = player == world.end() ? Json(nullptr) : player->at("placement");
    data["unverified_callers"] = Engine::UnverifiedCallers();
    data["world"] = std::move(world);
    data["personal_scripts"] = Diagnostics::ScriptSnapshot(PersonalScriptStatus());
    return data.dump(1, ' ', false, Json::error_handler_t::replace);
}

std::string Write(const Diagnostics::ReportFiles& aFiles)
{
    if (aFiles.job.part)
    {
        const auto folder = Diagnostics::WritePart(aFiles);
        return folder.empty() ? "Could not write this game's report."
                              : "Report saved to " + Diagnostics::Folders::ForPlayer(folder);
    }
    const auto zip = Diagnostics::Folders::ExportNow(aFiles.job.player);
    if (zip.empty())
        return "Could not export diagnostics.";
    const auto path = Diagnostics::Folders::ForPlayer(zip);
    Diagnostics::Folders::CopyToClipboard(path);
    return "Export saved to " + path;
}
} // namespace

void ObserveTraffic(const PacketView& aPacket)
{
    Wire::Buffer::Reader reader(aPacket.bytes);
    WorldId world{};
    Wire::Read(reader, world);
    uint64_t opcode{};
    if (reader.Failed() || !reader.ReadBits(opcode, 8))
        return;
    using enum Diagnostics::MessageWay;
    const auto way = aPacket.request ? (aPacket.incoming ? HostIn : Sent) : (aPacket.incoming ? Received : HostOut);
    const auto index = static_cast<unsigned>(opcode);
    const auto* name = aPacket.request ? RequestName(index) : NotifyName(index);
    Diagnostics::Messages().Add(
        {Now(), aPacket.tick, way, name, aPacket.peer, static_cast<uint32_t>(aPacket.bytes.size())});
}

std::vector<std::string> Performance(const NetworkGame* apNetwork)
{
    std::vector<std::string> lines;
    const auto frames = Diagnostics::Frames().Last(60000);
    if (frames.Frames < 2)
        lines.emplace_back("Waiting for frame timings.");
    else
        lines.push_back(std::format("Last {:.1f}s, frame p50 {:.1f} ms, p95 {:.1f} ms, co-op update p95 {:.2f} ms.",
                                    frames.Seconds, frames.FrameP50, frames.FrameP95, frames.UpdateP95));

    const auto usage = Diagnostics::Messages().NetworkUsage(Now(), 10000);
    if (usage.Milliseconds)
    {
        const double seconds = static_cast<double>(usage.Milliseconds) / 1000;
        lines.push_back(std::format("Network messages: {:.1f} KiB/s over {:.3g} s, before transport compression.",
                                    static_cast<double>(usage.Bytes) / 1024 / seconds, seconds));
    }
    else
        lines.emplace_back("Network messages: no complete sample yet.");
    if (!apNetwork)
        return lines;

    // Closed chat shows six lines. Reserve two for the summaries and one for overflow when needed.
    constexpr size_t kConnectionLines = 4;
    const auto rows = apNetwork->Connections();
    const auto shown = rows.size() > kConnectionLines ? kConnectionLines - 1 : rows.size();
    for (size_t i = 0; i < shown; ++i)
    {
        const auto& row = rows[i];
        auto line = std::format("{}: {} ms round trip, {:.1f}% reliable loss", row.name, row.quality.RoundTripMs,
                                row.quality.LossPercent);
        if (row.steamPingMs)
            line += std::format(", {} ms Steam ping", *row.steamPingMs);
        lines.push_back(std::move(line));
    }
    if (shown < rows.size())
        lines.push_back(std::format("Showing {} of {} connections.", shown, rows.size()));
    return lines;
}

std::string Reports::Start(ReportJob aJob, Game* apGame)
{
    if (Busy())
        return "Still writing diagnostics. Please try again shortly.";
    const bool part = aJob.part.has_value();
    Diagnostics::ReportFiles files{std::move(aJob)};
    if (part)
    {
        if (!apGame || apGame->World() != files.job.world)
            return "The party changed before the report could be taken.";
        files.root = Diagnostics::Folders::Reports();
        if (files.job.host)
            files.saves = Native::SaveDirectory();
        files.build = BuildCommit();
        files.snapshot = Snapshot(*apGame);
        files.timestamp = Now();
        files.log = Diagnostics::PluginLog().Since();
        files.messages = Diagnostics::Messages().Since();
    }
    try
    {
        m_writer = std::async(std::launch::async, &Write, std::move(files));
    }
    catch (const std::exception& error)
    {
        spdlog::warn("Could not start diagnostics writer: {}", error.what());
        return "Could not start the diagnostics writer.";
    }
    return part ? "Writing party report." : "Preparing diagnostic export.";
}

std::string Reports::Poll()
{
    if (!Busy() || m_writer.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return {};
    try
    {
        return m_writer.get();
    }
    catch (const std::exception& error)
    {
        spdlog::warn("Diagnostics write failed: {}", error.what());
        return "Could not write diagnostics.";
    }
}
} // namespace Coop::Runtime
