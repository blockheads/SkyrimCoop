#include <Messages/WorldMessages.h>
#include <TestHarness/Play/BaselineFixture.h>
#include <Opcodes.h>
#include <Play/CharacterMenu.h>
#include <Play/Online.h>
#include <Play/PartyHud.h>
#include <Play/PlaySession.h>
#include <Play/Reports.h>
#include <Play/Runtime.h>
#include <Play/SessionExit.h>
#include <Play/Storage.h>
#include <TestHarness/Play/DiagnosticProbe.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/PairStatus.h>
#include <TestHarness/Play/Session.h>
#include <Wire/Archive.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Creation.h>
#include <adapters/Saves/Install.h>
#include <core/Profile.h>
#include <format>
#include <game/NetworkGame.h>
#include <join/rules/JoinPanel.h>
#include <nlohmann/json.hpp>
#include <optional>
#include <spdlog/spdlog.h>
#include <string_view>
#include <utility>

namespace Coop::LocalPlay
{
namespace
{
std::unique_ptr<NetworkGame> s_session;
const Runtime::SessionExit<NetworkGame> s_exit{s_session};
std::map<std::string, uint64_t> s_bytes;
CopyProgress s_motion;
// Keep evidence after a scenario reloads, changes worlds or leaves the session.
uint64_t s_timeouts{};
uint64_t s_seenTimeouts{};
WorldId s_waitWorld{};

void ObserveWaits()
{
    auto* game = s_session->Playing();
    const auto world = game ? game->World() : WorldId{};
    const auto count = game ? game->Actors().Waiting().timeouts : 0;
    if (world != s_waitWorld || count < s_seenTimeouts)
        s_seenTimeouts = 0;
    s_timeouts += count - s_seenTimeouts;
    s_seenTimeouts = count;
    s_waitWorld = world;
}
uint64_t s_objectStates{};
QuestSnapshot s_journal;
std::optional<Runtime::PlaySession> s_play;
constexpr uint64_t kHostAccount = 909, kGuestAccount = 707;

std::optional<Runtime::CharacterMenu> s_menu;
Runtime::PartyHud s_hud;
TestHarness::SessionPicker s_picker;
PickMode s_mode{};
JoinPanel s_panel;
std::optional<JoinRow> s_picked;
std::string s_problem;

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
    if (!bytes && !aRequest && opcode == kNotifyEntry && s_session && s_session->Playing())
        spdlog::info("Story history at entry: {} grants", s_session->Playing()->StoryRewardCount());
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

void Retire()
{
    s_menu.reset();
    s_play.reset();
    s_session.reset();
}

std::unique_ptr<NetworkGame> Open(bool aHost, bool aAllowMenu = false)
{
    if (InSession() || Runtime::OnlineBusy() || !CanStart(aAllowMenu))
        return {};
    // A dismissed or superseded refusal no longer owns the panel.
    Retire();
    s_panel = {};
    s_picked.reset();
    // Let CanStart report world readiness so a permanent refusal reaches the caller immediately.
    s_problem = Runtime::SessionProblem();
    if (!s_problem.empty())
        return {};
    TestHarness::ObserveSession([] { return s_session.get(); });
    s_bytes.clear();
    s_motion = {};
    s_objectStates = 0;
    s_journal = {};
    s_hud.Clear();
    const auto local = aHost ? kHostAccount : kGuestAccount;
    const auto other = aHost ? kGuestAccount : kHostAccount;
    auto ports = Runtime::Ports();
    if (!aHost)
        ports.saves = &TestHarness::BaselineGuestSaves();
    auto session =
        std::make_unique<NetworkGame>(ports, Native::ReadInstall(), local, [other](uint16_t) { return other; });
    session->ObservePackets([](const PacketView& aPacket) {
        Runtime::ObserveTraffic(aPacket);
        if (!aPacket.incoming)
            CountPacket(aPacket.request, aPacket.bytes);
    });
    return session;
}

JoinPanel CurrentPanel()
{
    if (!s_play)
        return {};
    const bool idle = s_play->Idle();
    if (!s_menu)
        return DescribeJoin({.room = idle ? RoomState::Idle : RoomState::Hosting, .leaving = s_play->Leaving()});
    return DescribeJoin(s_menu->Facts(idle ? RoomState::Idle : RoomState::Connected));
}

void Respond(const JoinDecision& aDecision)
{
    if (!s_menu || !s_play)
        return;
    s_menu->Respond(aDecision);
    const auto facts = s_menu->Facts(s_play->Idle() ? RoomState::Idle : RoomState::Connected);
    // A click can be stale or the backup can fail. Record only the row the live menu accepted.
    if (aDecision.action == JoinAction::Choose && facts.choiceSent)
        s_picked = JoinRow{.character = aDecision.character};
    else if (aDecision.action == JoinAction::Create && facts.creating)
        s_picked = JoinRow{};
    s_panel = DescribeJoin(facts);
}

void SelectCharacter()
{
    if (!s_menu)
        return;
    if (s_mode == PickMode::Automatic)
    {
        // Pin the first menu row across refreshed offers. The final New row has no record.
        const auto& first = s_panel.choices.front().character;
        TestHarness::SessionRequest pick{0, std::nullopt};
        if (first)
        {
            pick.source = first->source;
            pick.character = first->shown.id;
        }
        s_picker = TestHarness::SessionPicker(pick);
        s_mode = PickMode::Requested;
    }
    const auto input = s_picker.Next(s_panel);
    if (input.action != JoinAction::Ignore)
        return Respond(input);
    s_menu->Notice(JoinReason::Refused, s_panel.message.empty() ? "The requested character was unavailable."
                                                               : s_panel.message);
    s_panel = CurrentPanel();
}

void ObserveMenu()
{
    if (!s_play)
        return;
    if (s_menu)
    {
        s_menu->Observe();
        if (s_play->Idle() && s_menu->Reason() == JoinReason::None && !s_play->Problem().empty())
        {
            const auto reason = s_session->Reason();
            s_menu->Notice(reason == JoinReason::None ? JoinReason::Ended : reason, s_play->Problem());
        }
    }
    s_panel = CurrentPanel();
    if (s_panel.state == JoinState::ChoosingCharacter)
        s_picked.reset(); // A refreshed offer needs another accepted pick.
    if (!s_menu || s_mode == PickMode::Interactive || s_play->Idle() || s_play->Leaving())
        return;
    if (s_panel.state == JoinState::ChoosingCharacter)
        SelectCharacter();
    if (s_menu->Reason() != JoinReason::None)
    {
        s_problem = s_panel.message;
        Disconnect();
    }
}

void HandleInput(const Ui::Intent& aInput)
{
    if (!s_menu)
        return;
    if (const auto* pick = std::get_if<Ui::PickCharacter>(&aInput))
        Respond(DecideJoinAction(s_panel, pick->revision, pick->row));
    else if (const auto* back = std::get_if<Ui::Back>(&aInput))
        Respond(DecideJoinAction(s_panel, back->revision, {}));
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
    using Json = nlohmann::json;
    auto rows = Json::array();
    for (const auto& row : s_panel.choices)
        rows.push_back(PickerRow(row));
    auto& join = aGame["join"];
    join = {{"state", JoinStateName(s_panel.state)},
            {"reason", JoinReasonName(s_panel.reason)},
            {"message", s_panel.message},
            {"details", s_panel.details},
            {"progress", s_panel.progress},
            {"joining", s_play && s_menu && Connecting() && !s_play->Leaving() && s_panel.reason == JoinReason::None},
            {"visible", s_panel.visible},
            {"revision", s_panel.revision},
            {"picked", s_picked ? PickerRow(*s_picked) : Json(nullptr)},
            {"characters", std::move(rows)}};
    const auto* game = s_session ? s_session->Playing() : nullptr;
    if (s_menu)
        join["key"] = std::format("steam:{}", kGuestAccount);
    if (s_menu && game)
    {
        const auto& stats = game->Transfer();
        join["ahead"] = stats.ahead;
        join["timings"] = {{"outcome", JoinStateName(s_panel.state)},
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
    return s_play && (!s_play->Idle() || Creating());
}

bool Creating()
{
    return s_menu && s_menu->Creating();
}

bool Active()
{
    return s_play.has_value();
}

uint16_t Host()
{
    auto session = Open(true);
    if (!session)
        return 0;
    auto& play = s_play.emplace(*session);
    const auto port = play.Host(kHostAccount);
    if (port)
    {
        s_session = std::move(session);
        s_panel = CurrentPanel();
    }
    else
    {
        s_problem = play.Problem();
        s_play.reset();
    }
    return port;
}

bool Connect(const TestHarness::SessionRequest& aRequest, PickMode aMode)
{
    auto session = Open(false, aMode != PickMode::Requested || aRequest.Creating());
    if (!session || !session->Connect(aRequest.port))
        return false;
    auto& play = s_play.emplace(*session);
    s_session = std::move(session);
    s_mode = aMode == PickMode::Automatic && !Native::Creation::MainMenu() ? PickMode::Requested : aMode;
    s_picker = TestHarness::SessionPicker(aRequest);
    s_menu.emplace(*s_session, play, Runtime::Creator()).Start(kGuestAccount);
    play.Joining(kGuestAccount);
    s_panel = CurrentPanel();
    return true;
}

void Disconnect()
{
    TestHarness::StopPairStatus();
    if (!InSession())
    {
        s_panel.visible = false;
        return Retire();
    }
    if (s_menu)
        s_menu->Stop();
    else if (s_play)
        s_play->Leave();
}

const Motion* CurrentMotion()
{
    auto* game = s_session ? s_session->Playing() : nullptr;
    return game ? &game->Movement() : nullptr;
}

void BetweenFrames()
{
    if (!s_play)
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
    s_play->BetweenFrames(Creating());
    ObserveWaits();
    ObserveMenu();
    const bool waiting = s_session->Playing() && s_session->Playing()->Life().Waiting() && !s_play->Leaving();
    const JoinPanel hidden{.revision = s_panel.revision};
    const auto* session = s_session->InParty() || waiting ? s_session.get() : nullptr;
    std::vector<Ui::Intent> inputs;
    for (const auto& command : s_hud.Draw(session, waiting ? hidden : s_panel, inputs))
        if (command.action == ChatAction::Leave && InSession())
            Disconnect();
    if (!waiting)
        for (const auto& input : inputs)
            HandleInput(input);
    // Keep a real refusal available to Copy and Back after the connection closes.
    if (InSession() || s_panel.visible)
        return;
    if (s_problem.empty())
        s_problem = s_play->Problem();
    spdlog::info("Local session closed: {}", s_problem);
    Retire();
}

bool Finish()
{
    Disconnect();
    BetweenFrames();
    return !s_session && s_hud.FinishReports();
}

bool Connecting()
{
    return s_session && (s_session->Connecting() || (s_session->Playing() && !s_session->InParty()));
}

DeathScreen ReadDeath()
{
    auto* game = s_session ? s_session->Playing() : nullptr;
    return game ? game->Life().Screen() : DeathScreen{};
}

std::string Problem()
{
    return s_play && !s_play->Problem().empty() ? s_play->Problem() : s_problem;
}

bool Installed()
{
    return s_session && s_session->InParty() && s_session->Playing()->Loading() == LoadResult::Loaded;
}

PartyFollower FollowerStatus(ActorLife aBody)
{
    if (auto* game = s_session ? s_session->Playing() : nullptr)
        if (const auto* follower = game->Companions().FindMember(aBody))
            return *follower;
    return {};
}

Conversation ConversationStatus()
{
    return s_session && s_session->Playing() ? s_session->Playing()->Conversations().Current() : Conversation{};
}

std::shared_ptr<const InventoryView> InventoryStatus()
{
    return s_session && s_session->Playing() ? s_session->Playing()->Items().Status() : nullptr;
}

LandingCounts SpellCounts()
{
    const auto* game = s_session ? s_session->Playing() : nullptr;
    return game ? game->SpellCounts() : LandingCounts{};
}

CombatLosses LostCombatWork()
{
    const auto* game = s_session ? s_session->Playing() : nullptr;
    return game ? game->LostCombatWork() : CombatLosses{};
}

bool PartyInCombat()
{
    return s_session && s_session->Playing() && s_session->Playing()->InCombat();
}

void ReadTraffic(nlohmann::json& aGame)
{
    using Json = nlohmann::json;
    const auto* game = s_session ? s_session->Playing() : nullptr;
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

CopyWaits ReadCopyWaits()
{
    auto waits = s_session && s_session->Playing() ? s_session->Playing()->Actors().Waiting() : CopyWaits{};
    waits.timeouts = s_timeouts;
    return waits;
}

CopyProgress SentMotion()
{
    return s_session ? s_motion : CopyProgress{};
}

std::shared_ptr<const CopyView> ActorStatus()
{
    return s_session && s_session->Playing() ? s_session->Playing()->Actors().Status() : nullptr;
}

std::optional<BodyTrack> ReadBody(BodyId aId)
{
    auto* game = s_session ? s_session->Playing() : nullptr;
    if (const auto* track = game ? game->Physics().Current(aId) : nullptr)
        return *track;
    return {};
}

ObjectProgress ReadObjects()
{
    const auto* game = s_session ? s_session->Playing() : nullptr;
    return {game ? game->CountObjects() : ObjectCounts{}, s_session ? s_objectStates : 0};
}

PairProgress ReadPair(ActorLife aVictim)
{
    auto* game = s_session ? s_session->Playing() : nullptr;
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
    return s_session && s_session->Playing() ? s_session->Playing()->Graphs().Played() : std::vector<GraphTime>{};
}

QuestSnapshot ReadQuestSnapshot()
{
    return s_session ? s_journal : QuestSnapshot{};
}

std::map<std::string, uint64_t> SentBytes()
{
    return s_session ? s_bytes : std::map<std::string, uint64_t>{};
}

Net::WireTotals Totals()
{
    return s_session ? s_session->Totals() : Net::WireTotals{};
}
} // namespace Coop::LocalPlay
