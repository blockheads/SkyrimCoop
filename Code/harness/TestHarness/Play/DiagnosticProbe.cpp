#include <Actor.h>
#include <BSCore/LockOrder.h>
#include <CrashHandler.h>
#include <Misc/GameVM.h>
#include <Opcodes.h>
#include <Play/Runtime.h>
#include <RTTI.h>
#include <SaveLoad.h>
#include <TestHarness/Play/DiagnosticProbe.h>
#include <TestHarness/Play/Exchanges.h>
#include <TestHarness/Play/SettingsWatch.h>
#include <adapters/Diagnostics/Outcomes.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <game/NetworkGame.h>
#include <memory>
#include <mutex>
#include <spdlog/spdlog.h>
#include <string>
#include <tools/rules/Chat.h>
#include <utility>
#include <vector>
#include <windows.h>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
SessionLookup s_lookup{};

Json Failure(const char* apReason)
{
    return {{"ok", false}, {"error", apReason}};
}

struct Counter
{
    uint64_t count{}, sum{}, maximum{};

    void Add(uint64_t aValue)
    {
        ++count;
        sum += aValue;
        maximum = std::max(maximum, aValue);
    }

    [[nodiscard]] Json Read() const
    {
        return {{"count", count}, {"sum", sum}, {"max", maximum}};
    }
};

// Native observations can arrive on workers. Copy or reset all four together before formatting.
struct Outcomes
{
    Counter damage, refused, storm, replay;
};
Outcomes s_outcomes;
std::mutex s_lock;

void Strike(float aDamage) noexcept
{
    if (!std::isfinite(aDamage) || aDamage <= 0)
        return;
    const auto hundredths = std::llround(std::min(double{aDamage} * 100, double{UINT32_MAX}));
    const std::lock_guard guard(s_lock);
    s_outcomes.damage.Add(static_cast<uint64_t>(hundredths));
}

void ProjectileFired(uint32_t aForm, bool aReplay) noexcept
{
    if (aForm != 0xE4CB5) // Storm Call's bolt
        return;
    const std::lock_guard guard(s_lock);
    (aReplay ? s_outcomes.replay : s_outcomes.storm).Add(1);
}

void Combat(Coop::ActorMode aMode) noexcept
{
    if (aMode != Coop::ActorMode::Copy)
        return;
    const std::lock_guard guard(s_lock);
    s_outcomes.refused.Add(1);
}

// Record each allowed 37542 call, including multiple lines between two reads. No engine pointer escapes.
struct Voice
{
    uint32_t speaker{};
    bool replay{};
    std::array<char, 512> file{};
};
std::array<Voice, 128> s_voices{};
uint64_t s_nextVoice{};

void Heard(uint32_t aSpeaker, const char* apFile, bool aReplay) noexcept
{
    if (!*apFile)
        return;
    const std::lock_guard guard(s_lock);
    auto& row = s_voices[s_nextVoice++ % s_voices.size()];
    row.speaker = aSpeaker;
    row.replay = aReplay;
    const auto size = strnlen(apFile, row.file.size());
    if (size < row.file.size())
        std::memcpy(row.file.data(), apFile, size + 1);
    else
        row.file.front() = '\0';
}

Json Flush(const Json& aRequest)
{
    const auto logger = spdlog::default_logger();
    if (!logger)
        return Failure("no active plugin log");
    logger->flush();
    if (!aRequest.contains("voices_since") && !aRequest.value("voice_mark", false))
        return {{"ok", true}};
    if (!s_lookup)
        return Failure("no native voice observation");
    const bool marked = aRequest.contains("voices_since");
    const auto since = aRequest.value("voices_since", uint64_t{});
    std::vector<Voice> rows;
    if (marked)
        rows.reserve(s_voices.size());
    uint64_t next{};
    {
        const std::lock_guard guard(s_lock);
        next = s_nextVoice;
        if (marked && since <= next && next - since <= s_voices.size())
            for (auto i = since; i < next; ++i)
                rows.push_back(s_voices[i % s_voices.size()]);
    }
    if (marked && (since > next || next - since != rows.size()))
        return Failure("voice observation window lost");
    auto voices = Json::array();
    for (const auto& row : rows)
    {
        if (!row.file.front())
            return Failure("voice filename too long");
        voices.push_back({{"actor", row.speaker}, {"replay", row.replay}, {"file", row.file.data()}});
    }
    return {{"ok", true}, {"next_voice", next}, {"voices", std::move(voices)}};
}

constexpr Coop::Native::OutcomeObserver kObserver{&Strike, &ProjectileFired, &Combat, &Heard};

// The session sends from the frame thread. No allocation or string lookup per packet.
std::array<Counter, kRequestOpcodeMax> s_requests{};
std::array<Counter, kNotifyOpcodeMax> s_notices{};
Counter s_pump;

Json Counters(bool aReset)
{
    Outcomes readings;
    {
        const std::lock_guard guard(s_lock);
        readings = aReset ? std::exchange(s_outcomes, Outcomes{}) : s_outcomes;
    }
    Json counters{{"session pump us", s_pump.Read()}};
    if (s_lookup)
    {
        counters["health asked"] = readings.damage.Read();
        counters["copy combat refused"] = readings.refused.Read();
        counters["projectile E4CB5"] = readings.storm.Read();
        counters["projectile E4CB5 relaunched"] = readings.replay.Read();
    }
    const auto sent = [&](auto& aRows, auto aName) {
        for (unsigned i = 0; i < aRows.size(); ++i)
        {
            if (aRows[i].count)
                counters[std::format("sent {} bytes", aName(i))] = aRows[i].Read();
            if (aReset)
                aRows[i] = {};
        }
    };
    sent(s_requests, RequestName);
    sent(s_notices, NotifyName);
    if (aReset)
        s_pump = {};
    Json reply{{"ok", true}, {"counters", std::move(counters)}};
    if (const auto* session = s_lookup ? s_lookup() : nullptr; session && session->InParty())
    {
        const auto wire = session->Totals();
        reply["wire"] = {{"sent", wire.SentBytes}, {"received", wire.ReceivedBytes}};
    }
    return reply;
}

struct Updates
{
    std::atomic<uint64_t> total, frozen, missingVm, saving, loading, overlaps, active;
};
Updates s_updates;

std::string Address(const void* apObject)
{
    return std::format("{:#x}", reinterpret_cast<uintptr_t>(apObject));
}

Json MemorySites(const Json& aRequest)
{
    Json sites = Json::object();
    if (const auto* session = s_lookup ? s_lookup() : nullptr)
    {
        sites["session"] = Address(session);
        sites["session_size"] = sizeof(*session);
        if (const auto* game = session->Playing())
        {
            sites["game"] = Address(game);
            sites["game_size"] = sizeof(*game);
        }
    }
    if (const auto form = aRequest.value("actor", 0u))
    {
        auto* actor = Coop::Runtime::Ready() ? Cast<Actor>(TESForm::GetById(form)) : nullptr;
        if (!actor || actor->IsDeleted())
            return Failure("no such live actor");
        sites["actor"] = Address(actor);
        sites["actor_base_slot"] = Address(&actor->baseForm);
        sites["actor_base"] = Address(actor->baseForm);
    }
    return {{"ok", true},
            {"thread", GetCurrentThreadId()},
            {"sites", std::move(sites)},
            {"updates",
             {{"total", s_updates.total.load()},
              {"frozen", s_updates.frozen.load()},
              {"vm_missing", s_updates.missingVm.load()},
              {"saving", s_updates.saving.load()},
              {"loading", s_updates.loading.load()},
              {"update_overlaps", s_updates.overlaps.load()}}}};
}

struct Walk
{
    std::array<void*, 16> frames{};
    int count{};
};

__declspec(noinline) void Capture(Walk* apWalk) noexcept
{
    apWalk->count = CrashHandler::CaptureStack(apWalk->frames.data(), static_cast<int>(apWalk->frames.size()));
}

// SKSE's camera stub has a frame but no unwind table (docs/re/systems/stack-walk.md).
Json StackWalk()
{
    constexpr uint8_t cCode[] = {0x41, 0x54,             // push r12
                                 0x41, 0x55,             // push r13
                                 0x48, 0x83, 0xEC, 0x28, // sub rsp, 28h
                                 0x48, 0x89, 0xC8,       // mov rax, rcx
                                 0x48, 0x89, 0xD1,       // mov rcx, rdx
                                 0xFF, 0xD0,             // call rax
                                 0x48, 0x83, 0xC4, 0x28, // add rsp, 28h
                                 0x41, 0x5D,             // pop r13
                                 0x41, 0x5C,             // pop r12
                                 0xC3};                  // ret
    constexpr size_t cReturnOffset = 16;
    const auto release = [](void* apPage) { VirtualFree(apPage, 0, MEM_RELEASE); };
    const std::unique_ptr<void, decltype(release)> stub(
        VirtualAlloc(nullptr, sizeof(cCode), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE), release);
    if (!stub)
        return Failure("could not allocate the stack fixture");
    std::memcpy(stub.get(), cCode, sizeof(cCode));
    DWORD previous{};
    if (!VirtualProtect(stub.get(), sizeof(cCode), PAGE_EXECUTE_READ, &previous) ||
        !FlushInstructionCache(GetCurrentProcess(), stub.get(), sizeof(cCode)))
        return Failure("could not prepare the stack fixture");
    Walk walk;
    using Call = void (*)(void (*)(Walk*) noexcept, Walk*);
    reinterpret_cast<Call>(stub.get())(&Capture, &walk);
    const auto expected = reinterpret_cast<uintptr_t>(stub.get()) + cReturnOffset;
    auto frames = Json::array();
    for (int i = 0; i < walk.count; ++i)
        frames.push_back(Address(walk.frames[static_cast<size_t>(i)]));
    return {{"ok", true},
            {"ends_at_stub", walk.count == 2 && reinterpret_cast<uintptr_t>(walk.frames[1]) == expected},
            {"stub_return", std::format("{:#x}", expected)},
            {"frames", std::move(frames)}};
}

// The guest's own menu can update one network turn before the host accepts the stack.
Json GuestItemCount(const Json& aRequest)
{
    const auto item = aRequest.value("item", uint64_t{});
    if (!item)
        return Failure("expected a base item");
    const auto* session = s_lookup ? s_lookup() : nullptr;
    auto* game = session && session->InParty() ? session->Playing() : nullptr;
    const auto* inventory = game ? game->HostItems() : nullptr;
    if (!inventory)
        return Failure("read guest inventory on the host");
    Json result{{"ok", true}, {"count", nullptr}};
    const auto view = game->Items().Status();
    const auto members = inventory->JoinOrder();
    if (view && members.size() == 2)
        for (const auto who : members)
            if (who != view->player)
                result["count"] = inventory->CountItem(who, Coop::ItemId{item});
    return result;
}

Json Report(const Json& aRequest)
{
    const auto* session = s_lookup ? s_lookup() : nullptr;
    auto* game = session && session->InParty() ? session->Playing() : nullptr;
    if (!game || !game->AcceptingInput())
        return Failure("join a live party before reporting a problem");
    const auto line = "/bug " + aRequest.value("text", std::string{});
    if (Coop::ParseCommand(line).action != Coop::ChatAction::Report)
        return Failure("expected a one-line bug description within the chat limit");
    // Submit exactly as PartyHud does. The host orders it and each HUD drains its resulting job.
    (void)game->Tools().Submit(line);
    return {{"ok", true}, {"submitted", true}};
}
} // namespace

void ObserveSession(SessionLookup aLookup)
{
    StopExchanges();
    s_lookup = aLookup;
    Coop::Native::g_outcomeObserver.store(aLookup ? &kObserver : nullptr);
}

void CountSent(bool aRequest, unsigned aOpcode, size_t aBytes)
{
    if (aRequest && aOpcode < s_requests.size())
        s_requests[aOpcode].Add(aBytes);
    if (!aRequest && aOpcode < s_notices.size())
        s_notices[aOpcode].Add(aBytes);
}

DiagnosticFrame::DiagnosticFrame() : m_start(Clock::now())
{
    if (s_updates.active.fetch_add(1))
    {
        ++s_updates.overlaps;
        m_start = {}; // Only the outer pump writes the timing sample.
    }
    ++s_updates.total;
    const auto* vm = SkyrimVM::Get();
    if (!vm)
        ++s_updates.missingVm;
    else if (vm->isFrozen)
        ++s_updates.frozen;
    if (const auto* save = BGSSaveLoadGame::Get())
    {
        if (save->globalFlags & BGSSaveLoadGame::kSaveGameSaving)
            ++s_updates.saving;
        if (save->globalFlags & BGSSaveLoadGame::kSaveGameLoading)
            ++s_updates.loading;
    }
}

DiagnosticFrame::~DiagnosticFrame()
{
    if (m_start != Clock::time_point{})
    {
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - m_start);
        s_pump.Add(static_cast<uint64_t>(elapsed.count()));
    }
    --s_updates.active;
}

Json ConnectionRows(const Coop::NetworkGame* apNetwork)
{
    if (!apNetwork && s_lookup)
        apNetwork = s_lookup();
    auto rows = Json::array();
    if (!apNetwork)
        return rows;
    for (const auto& connection : apNetwork->Connections())
    {
        const auto& quality = connection.quality;
        Json row{{"player_id", static_cast<uint32_t>(connection.player)},
                 {"player", connection.name},
                 {"connection", quality.Connection},
                 {"rtt_ms", quality.RoundTripMs},
                 {"rtt_variation_ms", quality.VariationMs},
                 {"loss_percent", quality.LossPercent},
                 {"reliable_in_flight_bytes", quality.ReliableInFlight},
                 {"queued_reliable_commands", quality.QueuedReliable}};
        if (connection.steamPingMs)
            row["steam_ping_ms"] = *connection.steamPingMs;
        rows.push_back(std::move(row));
    }
    return rows;
}

Json LockOrderStatus()
{
    // The serial status path serves both the socket and the 250 ms heartbeat.
    static Json s_reports = Json::array();
    static Json s_overlaps = Json::array();
    static Clock::time_point s_nextOverlapRead{};
    auto stats = LockOrder::GetStats();
    if (stats.Reports)
    {
        const auto previous = s_reports.size();
        // A worker reserves the count before logging and publishing. Retry until the text actually arrives.
        if (previous < std::min(stats.Reports, LockOrder::kMaxReports))
        {
            s_reports = LockOrder::GetReports();
            stats = LockOrder::GetStats();
        }
        const auto now = Clock::now();
        if (previous != s_reports.size() || now >= s_nextOverlapRead)
        {
            s_overlaps = LockOrder::GetOverlaps();
            s_nextOverlapRead = now + std::chrono::milliseconds(250);
        }
    }
    return {{"enabled", stats.Enabled}, {"disabled_by_request", stats.DisabledByRequest}, {"edges", stats.Edges},
            {"reports", s_reports}, {"overlaps", s_overlaps}, {"report_count", stats.Reports},
            {"tracked_depth", stats.TrackedDepth},
            {"too_deep", stats.TooDeep}, {"table_full", stats.TableFull}, {"table_resets", stats.TableResets},
            {"stretches_overlapped", stats.StretchesOverlapped}, {"unmeasured_hooks", stats.Unmeasured},
            {"pass_through_hooks", stats.PassThrough}};
}

std::optional<Json> DiagnosticProbe(std::string_view aCommand, const Json& aRequest)
{
    if (aCommand == "guest_item_count")
        return GuestItemCount(aRequest);
    if (aCommand == "bug_report")
        return Report(aRequest);
    if (aCommand == "flush_log")
        return Flush(aRequest);
    if ((aCommand == "counters" || aCommand == "memory_sites") && !s_updates.total.load())
        return Failure("between-frame session probe is not installed");
    if (aCommand == "body_settings")
        return BodySettings(aRequest);
    if (aCommand == "exchanges")
        return Exchanges(s_lookup ? s_lookup() : nullptr, aRequest.value("op", ""));
    if (aCommand == "counters")
        return Counters(aRequest.value("reset", false));
    if (aCommand == "memory_sites")
        return MemorySites(aRequest);
    if (aCommand == "stack_walk_check")
        return aRequest.value("ntdll", false) ? Failure("only the guarded stack walker is available") : StackWalk();
    return {};
}
} // namespace TestHarness
