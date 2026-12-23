#include <Forms/TESObjectCELL.h>
#include <Messages/WorldMessages.h>
#include <TestHarness/Play/Arrivals.h>
#include <TestHarness/Play/BaselineFixture.h>
#include <Opcodes.h>
#include <Play/CharacterMenu.h>
#include <Play/Online.h>
#include <Play/PartyHud.h>
#include <Play/PlaySession.h>
#include <Play/Reports.h>
#include <Play/Runtime.h>
#include <Play/Storage.h>
#include <PlayerCharacter.h>
#include <PluginOwner.h>
#include <RTTI.h>
#include <TestHarness/Play/DiagnosticProbe.h>
#include <TestHarness/Play/Exchanges.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/PairStatus.h>
#include <TestHarness/Play/Session.h>
#include <Wire/Archive.h>
#include <algorithm>
#include <chrono>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Creation.h>
#include <adapters/Saves/Install.h>
#include <core/Profile.h>
#include <format>
#include <game/NetworkGame.h>
#include <join/rules/JoinPanel.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <spdlog/spdlog.h>
#include <string_view>
#include <utility>

namespace Coop::LocalPlay
{
namespace
{
constexpr uint64_t kHostAccount = 909, kGuestAccount = 707;

struct LocalSession
{
    std::unique_ptr<NetworkGame> session;
    std::optional<Runtime::PlaySession> play;
    std::optional<Runtime::CharacterMenu> menu;
    Runtime::PartyHud hud;
    TestHarness::SessionPicker picker;
    PickMode mode{};
    JoinPanel panel;
    std::optional<JoinRow> picked;
    std::string problem;

    [[nodiscard]] Game* Playing() const
    {
        return session ? session->Playing() : nullptr;
    }

    void Retire()
    {
        // The menu borrows play and both borrow the network. Reports can outlive the visit.
        TestHarness::StopExchanges();
        menu.reset();
        play.reset();
        session.reset();
    }
};

const auto s_local = MakePluginOwner<LocalSession>();
std::map<std::string, uint64_t> s_bytes;
CopyProgress s_motion;
uint64_t s_objectStates{};
QuestSnapshot s_journal;
// Keep evidence after a scenario reloads, changes worlds or leaves the session. Times are the wall clock both games share.
nlohmann::json s_late = nlohmann::json::array();
nlohmann::json s_loads = nlohmann::json::array();
size_t s_seenLate{};
WorldId s_waitWorld{};

nlohmann::json CellOf(const TESObjectREFR* apRef)
{
    const auto* cell = apRef ? apRef->parentCell : nullptr;
    return cell ? nlohmann::json{{"id", cell->formID}, {"interior", cell->IsInterior()}} : nlohmann::json(nullptr);
}

void ObserveWaits()
{
    using namespace std::chrono;
    const auto now = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    auto* game = s_local->Playing();
    const auto world = game ? game->World() : WorldId{};
    if (world != s_waitWorld)
    {
        s_seenLate = 0;
        if (world != WorldId{})
            s_loads.push_back(now);
    }
    // The world has its name before its save is read. The load ends when this game is in it.
    const auto& saves = Runtime::Saves();
    if (!s_loads.empty() && (saves.Transferring() || saves.ChangingWorld()))
        s_loads.back() = now;
    s_waitWorld = world;
    const auto late = game ? game->Actors().Late() : std::span<const LateReveal>{};
    for (const auto& row : late.subspan(std::min(s_seenLate, late.size())))
        s_late.push_back({{"ms", now},
                          {"copy", row.copy.form},
                          {"player", row.kind == CopyKind::Player},
                          {"reason", row.reason},
                          {"age", row.age},
                          {"last_age", row.lastAge},
                          {"hidden", row.hidden},
                          {"cell", CellOf(Cast<TESObjectREFR>(TESForm::GetById(row.copy.form)))},
                          {"player_cell", CellOf(PlayerCharacter::Get())}});
    s_seenLate = late.size();
}

void CountPacket(bool aRequest, std::string_view aBytes)
{
    Wire::Buffer::Reader reader(aBytes);
    WorldId world{};
    Wire::Read(reader, world);
    uint64_t opcode{};
    if (reader.Failed() || !reader.ReadBits(opcode, 8))
        return;
    if (aRequest ? opcode == kRequestActorSample : opcode == kNotifyActorSample)
    {
        ++s_motion.samples;
        s_motion.bytes += aBytes.size();
    }
    if (!aRequest && opcode == kNotifyObjectState)
        ++s_objectStates;
    const auto index = static_cast<unsigned>(opcode);
    TestHarness::CountSent(aRequest, index, aBytes.size());
    auto& bytes = s_bytes[aRequest ? RequestName(index) : NotifyName(index)];
    if (!bytes && !aRequest && opcode == kNotifyEntry)
        if (const auto* game = s_local->Playing())
            spdlog::info("Story history at entry: {} grants", game->StoryRewardCount());
    if (!bytes && aRequest && opcode == kRequestCharacterSheet)
        spdlog::info("First character sheet packet: {} bytes including envelope", aBytes.size());
    bytes += aBytes.size();
    if (!aRequest && opcode == kNotifyQuests)
    {
        NotifyQuests page;
        page.DeserializeRaw(reader);
        if (!reader.Failed() && page.snapshot)
        {
            s_journal.bytes += aBytes.size();
            ++s_journal.pages;
            s_journal.records += page.records.size();
            for (const auto& record : page.records)
                if (!record.roles.empty())
                    ++s_journal.withRoles;
            s_journal.history += page.history.size();
        }
    }
}

std::unique_ptr<NetworkGame> Open(bool aHost, bool aAllowMenu = false)
{
    auto& local = *s_local;
    if (InSession() || Runtime::OnlineBusy() || !CanStart(aAllowMenu))
        return {};
    // A dismissed or superseded refusal no longer owns the panel.
    local.Retire();
    local.panel = {};
    local.picked.reset();
    // Let CanStart report world readiness so a permanent refusal reaches the caller immediately.
    local.problem = Runtime::SessionProblem();
    if (!local.problem.empty())
        return {};
    TestHarness::ObserveSession([] { return s_local->session.get(); });
    s_bytes.clear();
    s_motion = {};
    s_objectStates = 0;
    s_journal = {};
    local.hud.Clear();
    const auto account = aHost ? kHostAccount : kGuestAccount;
    const auto other = aHost ? kGuestAccount : kHostAccount;
    auto ports = Runtime::Ports();
    if (!aHost)
        ports.saves = &TestHarness::BaselineGuestSaves();
    auto session =
        std::make_unique<NetworkGame>(ports, Native::ReadInstall(), account, [other](uint16_t) { return other; });
    session->ObservePackets([](const PacketView& aPacket) {
        Runtime::ObserveTraffic(aPacket);
        TestHarness::ObserveExchange(aPacket);
        if (!aPacket.incoming)
            CountPacket(aPacket.request, aPacket.bytes);
    });
    return session;
}

JoinPanel CurrentPanel()
{
    const auto& local = *s_local;
    if (!local.play)
        return {};
    const bool idle = local.play->Idle();
    if (!local.menu)
        return DescribeJoin({.room = idle ? RoomState::Idle : RoomState::Hosting, .leaving = local.play->Leaving()});
    return DescribeJoin(local.menu->Facts(idle ? RoomState::Idle : RoomState::Connected));
}

void Respond(const JoinDecision& aDecision)
{
    auto& local = *s_local;
    if (!local.menu || !local.play)
        return;
    local.menu->Respond(aDecision);
    const auto facts = local.menu->Facts(local.play->Idle() ? RoomState::Idle : RoomState::Connected);
    // A click can be stale or the backup can fail. Record only the row the live menu accepted.
    if (aDecision.action == JoinAction::Choose && facts.choiceSent)
        local.picked = JoinRow{.character = aDecision.character};
    else if (aDecision.action == JoinAction::Create && facts.creating)
        local.picked = JoinRow{};
    local.panel = DescribeJoin(facts);
}

void SelectCharacter()
{
    auto& local = *s_local;
    if (!local.menu)
        return;
    if (local.mode == PickMode::Automatic)
    {
        // Pin the first menu row across refreshed offers. The final New row has no record.
        const auto& first = local.panel.choices.front().character;
        TestHarness::SessionRequest pick{0, std::nullopt};
        if (first)
        {
            pick.source = first->source;
            pick.character = first->shown.id;
        }
        local.picker = TestHarness::SessionPicker(pick);
        local.mode = PickMode::Requested;
    }
    const auto input = local.picker.Next(local.panel);
    if (input.action != JoinAction::Ignore)
        return Respond(input);
    local.menu->Notice(JoinReason::Refused,
                       local.panel.message.empty() ? "The requested character was unavailable." : local.panel.message);
    local.panel = CurrentPanel();
}

void ObserveMenu()
{
    auto& local = *s_local;
    if (!local.play)
        return;
    if (local.menu)
    {
        local.menu->Observe();
        if (local.play->Idle() && local.menu->Reason() == JoinReason::None && !local.play->Problem().empty())
        {
            const auto reason = local.session->Reason();
            local.menu->Notice(reason == JoinReason::None ? JoinReason::Ended : reason, local.play->Problem());
        }
    }
    local.panel = CurrentPanel();
    if (local.panel.state == JoinState::ChoosingCharacter)
        local.picked.reset(); // A refreshed offer needs another accepted pick.
    if (!local.menu || local.mode == PickMode::Interactive || local.play->Idle() || local.play->Leaving())
        return;
    if (local.panel.state == JoinState::ChoosingCharacter)
        SelectCharacter();
    if (local.menu->Reason() != JoinReason::None)
    {
        local.problem = local.panel.message;
        Disconnect();
    }
}

void HandleInput(const Ui::Intent& aInput)
{
    const auto& local = *s_local;
    if (!local.menu)
        return;
    if (const auto* pick = std::get_if<Ui::PickCharacter>(&aInput))
        Respond(DecideJoinAction(local.panel, pick->revision, pick->row));
    else if (const auto* back = std::get_if<Ui::Back>(&aInput))
        Respond(DecideJoinAction(local.panel, back->revision, {}));
}

std::string_view RowKind(CharacterSourceRow aSource)
{
    switch (aSource)
    {
    case CharacterSourceRow::Host:
        return "kept";
    case CharacterSourceRow::Local:
        return "mine";
    case CharacterSourceRow::Current:
        return "bring";
    case CharacterSourceRow::Created:
        return "created";
    }
    return {};
}

nlohmann::json PickerRow(const JoinRow& aRow)
{
    // New has no character id until the creator completes. Its menu key stays zero.
    const auto& pick = aRow.character;
    const CharacterLabel empty;
    const auto& label = pick ? pick->shown : empty;
    return {{"kind", pick ? RowKind(pick->source) : "new"},
            {"key", std::format("{:016x}", static_cast<uint64_t>(label.id))},
            {"name", label.name},
            {"level", label.level}};
}
} // namespace

void ReadJoin(nlohmann::json& aGame)
{
    const auto& local = *s_local;
    using Json = nlohmann::json;
    auto rows = Json::array();
    for (const auto& row : local.panel.choices)
        rows.push_back(PickerRow(row));
    const bool joining =
        local.play && local.menu && Connecting() && !local.play->Leaving() && local.panel.reason == JoinReason::None;
    auto& join = aGame["join"];
    join = {{"state", JoinStateName(local.panel.state)},
            {"reason", JoinReasonName(local.panel.reason)},
            {"message", local.panel.message},
            {"details", local.panel.details},
            {"progress", local.panel.progress},
            {"joining", joining},
            {"visible", local.panel.visible},
            {"revision", local.panel.revision},
            {"picked", local.picked ? PickerRow(*local.picked) : Json(nullptr)},
            {"characters", std::move(rows)}};
    const auto* game = local.Playing();
    if (local.menu)
        join["key"] = std::format("steam:{}", kGuestAccount);
    if (local.menu && game)
    {
        const auto& stats = game->Transfer();
        join["ahead"] = stats.ahead;
        join["timings"] = {{"outcome", JoinStateName(local.panel.state)},
                           {"world", static_cast<uint64_t>(game->World())},
                           {"payload_bytes", stats.payloadBytes},
                           {"against_held", stats.againstHeld},
                           {"from_store", stats.fromStore},
                           {"retried", stats.retried}};
    }
    auto players = Json::array();
    if (game)
        for (const auto& row : game->Tools().Roster())
            players.push_back({{"name", row.name}, {"host", row.host}, {"level", row.level}, {"health", row.health}});
    aGame["players"] = std::move(players);
}

bool CanStart(bool aAllowMenu)
{
    if (Runtime::Saves().ChangingWorld() || Native::Creation::Loading() || Native::ReadingItems())
        return false;
    return Native::Creation::MainMenu() ? aAllowMenu : Runtime::Ready();
}

bool InSession()
{
    const auto& play = s_local->play;
    return play && (!play->Idle() || Creating());
}

bool Creating()
{
    const auto& menu = s_local->menu;
    return menu && menu->Creating();
}

bool Active()
{
    return s_local->play.has_value();
}

uint16_t Host()
{
    auto& local = *s_local;
    auto session = Open(true);
    if (!session)
        return 0;
    auto& play = local.play.emplace(*session);
    const auto port = play.Host(kHostAccount);
    if (port)
    {
        local.session = std::move(session);
        local.panel = CurrentPanel();
    }
    else
    {
        local.problem = play.Problem();
        local.play.reset();
    }
    return port;
}

bool Connect(const TestHarness::SessionRequest& aRequest, PickMode aMode)
{
    auto& local = *s_local;
    auto session = Open(false, aMode != PickMode::Requested || aRequest.Creating());
    if (!session || !session->Connect(aRequest.port))
        return false;
    auto& play = local.play.emplace(*session);
    local.session = std::move(session);
    local.mode = aMode == PickMode::Automatic && !Native::Creation::MainMenu() ? PickMode::Requested : aMode;
    local.picker = TestHarness::SessionPicker(aRequest);
    local.menu.emplace(*local.session, play, Runtime::Creator()).Start(kGuestAccount);
    play.Joining(kGuestAccount);
    local.panel = CurrentPanel();
    return true;
}

void Disconnect()
{
    auto& local = *s_local;
    TestHarness::StopExchanges();
    TestHarness::StopPairStatus();
    if (!InSession())
    {
        local.panel.visible = false;
        return local.Retire();
    }
    if (local.menu)
        local.menu->Stop();
    else if (local.play)
        local.play->Leave();
}

const Motion* CurrentMotion()
{
    auto* game = s_local->Playing();
    return game ? &game->Movement() : nullptr;
}

void BetweenFrames()
{
    auto& local = *s_local;
    if (!local.play)
        return;
#if COOP_PROFILER
    static unsigned frames{};
    if (++frames % 30 == 0 && TracyIsConnected)
    {
        const auto line = Totals();
        PROFILE_PLOT("line sent", static_cast<int64_t>(line.SentBytes));
        PROFILE_PLOT("line received", static_cast<int64_t>(line.ReceivedBytes));
    }
#endif
    local.play->BetweenFrames(Creating());
    ObserveWaits();
    TestHarness::ObserveArrivals();
    ObserveMenu();
    const auto* game = local.Playing();
    const bool waiting = game && game->Life().Waiting() && !local.play->Leaving();
    const JoinPanel hidden{.revision = local.panel.revision};
    const auto* session = local.session->InParty() || waiting ? local.session.get() : nullptr;
    std::vector<Ui::Intent> inputs;
    for (const auto& command : local.hud.Draw(session, waiting ? hidden : local.panel, inputs))
        if (command.action == ChatAction::Leave && InSession())
            Disconnect();
    if (!waiting)
        for (const auto& input : inputs)
            HandleInput(input);
    // Keep a real refusal available to Copy and Back after the connection closes.
    if (InSession() || local.panel.visible)
        return;
    if (local.problem.empty())
        local.problem = local.play->Problem();
    spdlog::info("Local session closed: {}", local.problem);
    local.Retire();
}

bool Finish()
{
    auto& local = *s_local;
    // The normal frame driver advances departure and restores the guest's original game.
    if (local.session)
        Disconnect();
    return !local.session && local.hud.FinishReports();
}

bool Connecting()
{
    const auto& session = s_local->session;
    return session && (session->Connecting() || (session->Playing() && !session->InParty()));
}

DeathScreen ReadDeath()
{
    const auto* game = s_local->Playing();
    return game ? game->Life().Screen() : DeathScreen{};
}

std::string Problem()
{
    const auto& local = *s_local;
    return local.play && !local.play->Problem().empty() ? local.play->Problem() : local.problem;
}

bool Installed()
{
    const auto& session = s_local->session;
    return session && session->InParty() && session->Playing()->Loading() == LoadResult::Loaded;
}

PartyFollower FollowerStatus(ActorLife aBody)
{
    if (auto* game = s_local->Playing())
        if (const auto* follower = game->Companions().FindMember(aBody))
            return *follower;
    return {};
}

Conversation ConversationStatus()
{
    auto* game = s_local->Playing();
    return game ? game->Conversations().Current() : Conversation{};
}

std::shared_ptr<const InventoryView> InventoryStatus()
{
    const auto* game = s_local->Playing();
    return game ? game->Items().Status() : nullptr;
}

LandingCounts SpellCounts()
{
    const auto* game = s_local->Playing();
    return game ? game->SpellCounts() : LandingCounts{};
}

CombatLosses LostCombatWork()
{
    const auto* game = s_local->Playing();
    return game ? game->LostCombatWork() : CombatLosses{};
}

bool PartyInCombat()
{
    const auto* game = s_local->Playing();
    return game && game->InCombat();
}

void ReadTraffic(nlohmann::json& aGame)
{
    using Json = nlohmann::json;
    const auto* game = s_local->Playing();
    if (!game)
        return;
    if (const auto difficulty = game->Tools().Difficulty())
        aGame["party_difficulty"] = *difficulty;
    const auto saves = game->Transfer();
    aGame["save_sync"] = {{"ahead", saves.ahead},
                          {"ahead_bytes", saves.aheadBytes},
                          {"ahead_dropped", saves.aheadDropped},
                          {"superseded", saves.superseded},
                          {"deferred", saves.deferred},
                          {"world_bytes", saves.payloadBytes},
                          {"reused", saves.fromStore},
                          {"prefix", saves.againstHeld},
                          {"retried", saves.retried}};

    const auto volume = [](const BodyTraffic::Volume& aCount) {
        return Json{{"samples", aCount.samples}, {"bytes", aCount.bytes}};
    };
    auto rows = Json::array();
    for (const auto& [player, counts] : game->BodyTrafficByViewer())
        rows.push_back({{"viewer", static_cast<uint32_t>(player)},
                        {"sampled", volume(counts.sampled)},
                        {"budgeted", volume(counts.budgeted)},
                        {"withheld", volume(counts.withheld)},
                        {"sent", volume(counts.sent)},
                        {"parts", counts.sentParts},
                        {"position_escapes", counts.positionEscapes}});
    aGame["body_traffic"] = std::move(rows);
}

nlohmann::json CopyWaitReport()
{
    auto* game = s_local->Playing();
    const auto waits = game ? game->Actors().Waiting() : CopyWaits{};
    return {{"count", waits.count},
            {"oldest_ms", waits.oldestMs},
            {"draw_corrections", waits.drawCorrections},
            {"late", s_late},
            {"loads", s_loads}};
}

CopyProgress SentMotion()
{
    return s_local->session ? s_motion : CopyProgress{};
}

std::shared_ptr<const CopyView> ActorStatus()
{
    auto* game = s_local->Playing();
    return game ? game->Actors().Status() : nullptr;
}

std::optional<BodyTrack> ReadBody(BodyId aId)
{
    const auto* game = s_local->Playing();
    if (const auto* track = game ? game->Physics().Current(aId) : nullptr)
        return *track;
    return {};
}

const void* PlayingGame()
{
    return s_local->Playing();
}

ObjectProgress ReadObjects()
{
    const auto& local = *s_local;
    const auto* game = local.Playing();
    return {game ? game->CountObjects() : ObjectCounts{}, local.session ? s_objectStates : 0};
}

PairProgress ReadPair(ActorLife aVictim)
{
    auto* game = s_local->Playing();
    const auto view = ActorStatus();
    if (!game || !view)
        return {};
    PairProgress progress{game->Kills().Totals(), game->Kills().Settled()};
    const auto* track = game->Movement().Current(aVictim.actor);
    if (track && track->latest.body == aVictim)
    {
        progress.guestFall = track->writer != view->host && !track->resting;
        progress.hostRest = track->writer == view->host && track->resting && track->latest.place.lying;
    }
    return progress;
}

std::vector<GraphTime> Played()
{
    auto* game = s_local->Playing();
    return game ? game->Graphs().Played() : std::vector<GraphTime>{};
}

QuestSnapshot ReadQuestSnapshot()
{
    return s_local->session ? s_journal : QuestSnapshot{};
}

std::map<std::string, uint64_t> SentBytes()
{
    return s_local->session ? s_bytes : std::map<std::string, uint64_t>{};
}

Net::WireTotals Totals()
{
    const auto& session = s_local->session;
    return session ? session->Totals() : Net::WireTotals{};
}
} // namespace Coop::LocalPlay
