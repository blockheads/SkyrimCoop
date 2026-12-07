#include <join/JoinService.h>

#include <join/GameLoadFailedEvent.h>
#include <Messages/DeathMessages.h>

#include <join/CharacterChoice.h>
#include <join/IJoinBridge.h>
#include <core/ConnectedEvent.h>
#include <core/DisconnectedEvent.h>
#include <join/GameLoadedEvent.h>
#include <join/NewGameEvent.h>
#include <core/SessionNoticeEvent.h>
#include <core/UpdateEvent.h>
#include <Messages/AuthenticationResponse.h>
#include <Messages/JoinMessages.h>
#include <core/JoinRefusal.h>
#include <join/SaveService.h>
#include <join/SaveStore.h>
#include <core/SessionService.h>
#include <join/SteamService.h>
#include <core/TransportService.h>
#include <core/World.h>
#include <core/Profile.h>

#include <random>

namespace
{
using Clock = std::chrono::steady_clock;
double Since(Clock::time_point aStart) noexcept
{
    return std::chrono::duration<double, std::milli>(Clock::now() - aStart).count();
}

uint64_t NewCharacterId() noexcept
{
    std::random_device random;
    const uint64_t cId = (static_cast<uint64_t>(random()) << 32) | random();
    return cId ? cId : 1;
}
}

JoinService::JoinService(World& aWorld, entt::dispatcher& aDispatcher, IJoinBridge& aBridge) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_bridge(aBridge)
{
    m_world.GetTransport().SetJoinOffer([this] {
        // A game joining as it is (a reconnect, a direct connection) plays its own character, made now.
        if (!m_characterId && !AsksCharacters())
            m_characterId = NewCharacterId();
        return TransportService::JoinOffer{PlayerKey(), m_characterId, WantsWorld(), HasCharacter(), AsksCharacters(), HeldSaves()};
    });
    Listen<UpdateEvent, &JoinService::OnUpdate>(m_connections, aDispatcher, this);
    Listen<AuthenticationResponse, &JoinService::OnAuthentication>(m_connections, aDispatcher, this);
    Listen<NotifySaveChunk, &JoinService::OnSaveChunk>(m_connections, aDispatcher, this);
    Listen<NotifySaveWaiting, &JoinService::OnSaveWaiting>(m_connections, aDispatcher, this);
    Listen<NotifyCharacterChoices, &JoinService::OnCharacterChoices>(m_connections, aDispatcher, this);
    Listen<ConnectedEvent, &JoinService::OnConnected>(m_connections, aDispatcher, this);
    Listen<DisconnectedEvent, &JoinService::OnDisconnected>(m_connections, aDispatcher, this);
    Listen<GameLoadFailedEvent, &JoinService::OnGameLoadFailed>(m_connections, aDispatcher, this);
    Listen<GameLoadedEvent, &JoinService::OnGameLoaded>(m_connections, aDispatcher, this);
    Listen<NewGameEvent, &JoinService::OnNewGame>(m_connections, aDispatcher, this);
    Listen<NotifyPartyReload, &JoinService::OnPartyReload>(m_connections, aDispatcher, this);
}

std::string JoinService::PlayerKey() const noexcept
{
    if (!m_playerKey.empty())
        return m_playerKey;
    if (const auto* pSteam = m_world.ctx().find<SteamService>())
        if (const auto cId = pSteam->JoinedAs())
            return std::format("steam:{}", cId);
    return m_bridge.PlayerId();
}

std::string JoinService::WorldId() const noexcept
{
    return std::format("{}/{:08X}", m_bridge.PlayerId(), m_bridge.CurrentCharacter());
}

std::vector<std::string> JoinService::HeldSaves() const noexcept
{
    return m_bridge.HeldSaves();
}

const JoinStatus& JoinService::GetStatus() const noexcept
{
    return m_status.Current == JoinStatus::State::kIdle ? m_world.GetTransport().GetJoinStatus() : m_status;
}

bool JoinService::Join(const std::string& acEndpoint, bool aChoose) noexcept
{
    if (m_creatingCharacter)
        return false;
    // A game hosting alone (a new game or a save of its own) steps down to join.
    if (auto* pSteam = m_world.ctx().find<SteamService>(); pSteam && !IsJoining() && !pSteam->StepDown())
    {
        spdlog::warn("JoinService: no join: friends are in this game's session");
        return false;
    }
    if (IsJoining() || m_world.GetTransport().IsConnected())
    {
        spdlog::warn("JoinService: no join (joining {}, connected {})", IsJoining(), m_world.GetTransport().IsConnected());
        return false;
    }
    m_metrics = {};
    m_metrics.Outcome = "joining";
    m_joinStarted = Clock::now();
    m_world.GetSessionService().JoinStarts();
    m_partyReload = false;
    m_playerKey.clear();
    m_playerKey = PlayerKey();
    m_fromMainMenu = m_bridge.IsAtMainMenu();
    // A character made for a join that failed joins, or is a row of the next pick.
    m_brought = m_createdCharacter;
    if (!m_fromMainMenu && !m_brought)
    {
        m_brought = ReadBrought();
        // Still the character it joined as (no save loaded since): that one, as played in that world.
        if (m_joinedCharacter && m_characterId)
        {
            m_brought->CharacterId = m_characterId;
            m_brought->LastWorld = m_hostWorld;
        }
    }
    m_characterId = m_brought ? m_brought->CharacterId : 0;
    // At the main menu the host lists this player's characters: the player picks, or the first row joins.
    m_choose = aChoose || m_fromMainMenu;
    m_pickFirst = !aChoose;
    m_chosen = false;
    spdlog::info("JoinService: joining {} as {}, {}", acEndpoint, PlayerKey(),
                 m_brought ? std::format("bringing {} (level {})", m_brought->Name, m_brought->Level) : "from the main menu");
    SaveStore::Check(m_bridge);
    m_metrics.HeldSaves = HeldSaves().size();
    m_endpoint = acEndpoint;
    m_save = {};
    m_reached = false;
    To(Step::kConnecting, JoinStatus::State::kConnecting);
    if (!m_world.GetTransport().Connect(acEndpoint))
    {
        Fail("unreachable");
        return false;
    }
    return true;
}

PlayerRecord JoinService::ReadBrought() const noexcept
{
    PlayerRecord record = m_bridge.ReadPlayer();
    record.Knowledge = m_bridge.ReadKnowledge();
    record.CharacterId = NewCharacterId();
    return record;
}

std::vector<PlayerRecord> JoinService::Mine() noexcept
{
    std::vector<PlayerRecord> mine;
    for (const std::string& cData : m_bridge.ReadCharacters())
        if (auto record = CharacterRecords::DecodeOne(cData); record && record->Account == m_playerKey)
            mine.push_back(std::move(*record));
    return mine;
}

void JoinService::Cancel(const std::string& acReason) noexcept
{
    m_bridge.CancelCharacterCreation();
    m_step = Step::kIdle;
    m_playerKey.clear();
    m_save = {};
    m_brought.reset();
    m_joinedCharacter.reset();
    m_partyReload = false;
    m_tries = 0;
    m_status = acReason.empty() ? JoinStatus{} : JoinRefusal::Ended(acReason);
}

void JoinService::To(Step aStep, JoinStatus::State aState) noexcept
{
    m_step = aStep;
    m_status = {aState};
    m_waited = 0.0;
}

void JoinService::Fail(const char* acpReason) noexcept
{
    Fail(JoinRefusal::Failed(acpReason));
}

void JoinService::Fail(JoinStatus aStatus) noexcept
{
    m_metrics.Outcome = aStatus.Reason;
    m_metrics.TotalMs = Since(m_joinStarted);
    m_save = {};
    spdlog::error("JoinService: couldn't join ({}): {}", aStatus.Reason, aStatus.Message);
    m_bridge.CancelCharacterCreation();
    const bool cConnected = m_world.GetTransport().IsConnected();
    m_step = Step::kIdle;
    m_status = std::move(aStatus);
    if (cConnected)
        m_world.GetTransport().Close();
    m_dispatcher.trigger(SessionNoticeEvent{"Couldn't join: " + m_status.Message});
}

void JoinService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    PROFILE_ZONE("JoinService::OnUpdate");
    m_bridge.FinishWork();
    // Leftovers (a crash mid-load, an older build) go before the player can press Continue.
    const bool cAtMainMenu = m_bridge.IsAtMainMenu();
    if (cAtMainMenu && !m_atMainMenu)
        DropScratchSaves();
    m_atMainMenu = cAtMainMenu;
    const auto cLimit = SaveList::For(cAtMainMenu, m_world.GetTransport().IsConnected() && !m_world.IsHosting());
    if (cLimit != std::exchange(m_saveListLimit, cLimit))
        m_bridge.LimitSaveList(cLimit);
    const auto cCreation = m_bridge.PollCharacterCreation();
    using Creation = IJoinBridge::Creation;
    m_creatingCharacter = cCreation == Creation::kStarting || cCreation == Creation::kCustomizing || cCreation == Creation::kFinalizing;
    if (m_step == Step::kCreating)
    {
        if (cCreation == Creation::kComplete)
            return FinishCreation();
        if (cCreation == Creation::kFailed || cCreation == Creation::kIdle)
            return Fail("creation_failed");
        if (cCreation == Creation::kCustomizing)
        {
            m_waited = 0.0; // there is no deadline on choosing a face or a name
            return;
        }
        m_waited += acEvent.Delta;
        if (m_waited > kLoadSeconds)
            Fail("creation_failed");
        return;
    }
    if (m_step == Step::kIdle)
        return;
    m_waited += acEvent.Delta;
    if (m_step == Step::kConnecting && m_world.GetTransport().IsConnected())
    {
        m_reached = true;
        To(Step::kChecking, JoinStatus::State::kChecking);
    }
    switch (m_step)
    {
    case Step::kConnecting:
    case Step::kChecking:
    case Step::kJoining:
        if (m_waited > (m_partyReload ? kLoadSeconds : kConnectSeconds))
            Fail(m_reached ? "lost_connection" : "unreachable");
        break;
    case Step::kReceiving:
        if (m_waited > kChunkSeconds)
            Fail("transfer_failed");
        break;
    case Step::kPlacing:
        if (m_bridge.PlaceBesideHost())
            JoinSession();
        else if (m_waited > kConnectSeconds)
            Fail("placement_failed");
        break;
    case Step::kLoading:
        if (m_waited > kLoadSeconds)
            Fail("transfer_failed");
        break;
    case Step::kReconnectWait:
        if (m_waited > kRetrySeconds)
            Reconnect();
        break;
    case Step::kReconnecting:
        if (m_waited > kReconnectSeconds)
        {
            Retry();
            m_world.GetTransport().Close();
        }
        break;
    default: break;
    }
}

void JoinService::OnAuthentication(const AuthenticationResponse& acResponse) noexcept
{
    using enum AuthenticationResponse::ResponseType;
    if (!acResponse.World.empty())
        m_hostWorld = acResponse.World;
    if (m_step != Step::kConnecting && m_step != Step::kChecking && m_step != Step::kReceiving && m_step != Step::kJoining)
        return;
    if (acResponse.Type == kNoCharacter && WantsWorld() && m_fromMainMenu && !m_brought)
        return BeginCreation();
    if (acResponse.Type == kWorldFollows && m_step != Step::kJoining)
    {
        spdlog::info("JoinService: the host's gate passed; receiving its save");
        m_reached = true;
        m_worldRequested = Clock::now();
        m_metrics.CheckMs = Since(m_joinStarted) - m_metrics.CreationMs;
        To(Step::kReceiving, JoinStatus::State::kReceivingWorld);
        return;
    }
    if (acResponse.Type != kAccepted)
        Fail(m_world.GetTransport().GetJoinStatus().Current == JoinStatus::State::kRefused ? m_world.GetTransport().GetJoinStatus()
                                                                                        : JoinRefusal::Failed("transfer_failed"));
}

void JoinService::BeginCreation() noexcept
{
    m_creationStarted = Clock::now();
    To(Step::kCreating, JoinStatus::State::kCreatingCharacter);
    m_creatingCharacter = true;
    // The refused transport closes; Steam's identity, lobby and tunnel stay alive.
    m_world.GetTransport().Close();
    if (!m_bridge.BeginCharacterCreation())
    {
        m_creatingCharacter = false;
        return Fail("creation_unavailable");
    }
    spdlog::info("JoinService: creating a character for {} at {}", PlayerKey(), m_endpoint);
}

void JoinService::FinishCreation() noexcept
{
    m_metrics.CreationMs += Since(m_creationStarted);
    m_creatingCharacter = false;
    m_createdCharacter = ReadBrought();
    m_brought = m_createdCharacter;
    m_characterId = m_brought->CharacterId;
    m_fromMainMenu = false;
    spdlog::info("JoinService: {} finished creation; resuming join to {}", m_brought->Name, m_endpoint);
    ConnectAgain();
}

void JoinService::ConnectAgain() noexcept
{
    m_reached = false;
    m_save = {};
    To(Step::kConnecting, JoinStatus::State::kConnecting);
    if (!m_world.GetTransport().Connect(m_endpoint))
        Fail("unreachable");
}

void JoinService::OnCharacterChoices(const NotifyCharacterChoices& acChoices) noexcept
{
    if (AsksCharacters() && (m_step == Step::kConnecting || m_step == Step::kChecking))
        OfferCharacters(acChoices.Characters);
}

void JoinService::OfferCharacters(const std::vector<CharacterSummary>& acKept) noexcept
{
    m_mine = Mine();
    auto options = CharacterChoice::Options(acKept, m_mine, m_brought ? &*m_brought : nullptr, m_fromMainMenu);
    To(Step::kChoosing, JoinStatus::State::kChoosingCharacter);
    m_status.Options = std::move(options);
    // The host closes this connection; the pick joins on a new one (Steam's tunnel stays).
    m_world.GetTransport().Close();
    spdlog::info("JoinService: {} picks one of {} characters ({} kept in the host's save, {} here)", PlayerKey(), m_status.Options.size(),
                 acKept.size(), m_mine.size());
    if (m_status.Options.size() == 1 || m_pickFirst)
        Choose(0);
}

bool JoinService::Choose(size_t aIndex) noexcept
{
    if (m_step != Step::kChoosing || aIndex >= m_status.Options.size())
        return false;
    using enum CharacterOption::Kind;
    const CharacterOption cOption = m_status.Options[aIndex];
    m_chosen = true;
    m_characterId = cOption.Id;
    spdlog::info("JoinService: plays {} ({}) as {:016x}", cOption.Name.empty() ? "a new character" : cOption.Name, static_cast<int>(cOption.Type),
                 m_characterId);
    if (cOption.Type == kNew)
    {
        BeginCreation();
        return true;
    }
    // This machine's copy goes along (the host's save may keep another: CharacterChoice::Applies).
    if (cOption.Type != kBring && !(m_brought && m_brought->CharacterId == cOption.Id))
    {
        const auto cMine = std::ranges::find(m_mine, cOption.Id, &PlayerRecord::CharacterId);
        m_brought = cMine != m_mine.end() ? std::optional(*cMine) : std::nullopt;
    }
    ConnectAgain();
    return true;
}

void JoinService::Decline() noexcept
{
    if (m_step != Step::kChoosing)
        return;
    spdlog::info("JoinService: the player backed out of the join");
    Cancel("");
    // Its own world, which stepped down for the invite, hosts again.
    if (auto* pSteam = m_world.ctx().find<SteamService>())
    {
        pSteam->Leave();
        if (!m_bridge.IsAtMainMenu())
            pSteam->Host();
    }
}

void JoinService::CreationHostLost() noexcept
{
    if (m_step == Step::kCreating || m_step == Step::kChoosing)
        Fail("lost_connection");
}

void JoinService::OnSaveWaiting(const NotifySaveWaiting&) noexcept
{
    // The host's game cannot save yet: the join waits as long as the host does, and says why.
    if (m_step != Step::kReceiving || m_metrics.Chunks)
        return;
    m_waited = 0.0;
    m_status.Message = kWaitingForSave;
}

void JoinService::OnSaveChunk(const NotifySaveChunk& acChunk) noexcept
{
    PROFILE_ZONE("Receive world block");
    // A save sent ahead is GuestSaves's.
    if (m_step != Step::kReceiving || acChunk.Ahead)
        return;
    if (m_metrics.Chunks == 0)
    {
        m_status.Message.clear(); // no longer waiting for the host's save
        m_metrics.WaitForWorldMs = Since(m_worldRequested);
        m_transferStarted = Clock::now();
    }
    if (!m_save.Add(acChunk))
        return Fail("transfer_failed");
    ++m_metrics.Chunks;
    m_metrics.WorldBytes = acChunk.Size;
    m_metrics.PayloadBytes += acChunk.Data.size();
    m_metrics.AgainstHeld = !acChunk.Base.empty();
    m_waited = 0.0;
    m_status.Progress = m_save.Progress();
    if (!m_save.Complete())
        return;

    m_metrics.TransferMs = Since(m_transferStarted);
    const auto cDecodeStart = Clock::now();
    const auto cStream = std::exchange(m_save, {}).Get();
    const auto cImage = SaveStore::Decode(m_bridge, cStream);
    m_metrics.DecodeMs = Since(cDecodeStart);
    spdlog::info("JoinService: the host's save is here ({} bytes for an image of {}, {})", cStream.Data.size(), cStream.Size,
                 cStream.Base.empty() ? "whole" : "against a held save");
    if (!cImage && !cStream.Base.empty() && !SaveStore::Read(m_bridge, cStream.Base))
    {
        // Its base went from the store meanwhile: the host sends it against what is held now.
        spdlog::warn("JoinService: the save came against a held save that is gone: asking again");
        m_metrics.Chunks = 0;
        m_metrics.PayloadBytes = 0;
        SaveHeldRequest held;
        held.Saves = HeldSaves();
        m_world.GetTransport().Send(held);
        return;
    }
    if (!cImage)
        return Fail("transfer_failed");
    SaveStore::Keep(m_bridge, cStream.Save, *cImage);
    LoadImage(*cImage);
}

void JoinService::LoadImage(const std::string& acImage) noexcept
{
    const auto cFiles = SaveTransfer::Unpack(acImage);
    if (!cFiles)
        return Fail("transfer_failed");
    // Our connection goes while the save loads; the join after it is a new one.
    To(Step::kLoading, JoinStatus::State::kLoading);
    m_world.GetTransport().Close();
    m_loadStarted = Clock::now();
    const bool cWritten = m_bridge.WriteAndLoad(kJoinSave, *cFiles);
    m_metrics.WriteMs = Since(m_loadStarted);
    m_loadStarted = Clock::now();
    if (!cWritten)
    {
        m_bridge.DeleteSave(kJoinSave); // a part may be written: never one for Continue
        Fail("transfer_failed");
    }
}

void JoinService::DropScratchSaves() noexcept
{
    for (const char* cpName : SaveNames::kScratch)
        m_bridge.DeleteSave(cpName);
}

void JoinService::OnNewGame(const NewGameEvent&) noexcept
{
    m_joinedCharacter.reset();
}

void JoinService::OnGameLoaded(const GameLoadedEvent&) noexcept
{
    // A scratch save, once loaded, is not this game's playthrough.
    DropScratchSaves();
    // A save of the player's own: the game no longer plays the character it joined as.
    if (m_step == Step::kIdle)
        m_joinedCharacter.reset();
    if (m_step == Step::kLoading)
    {
        m_metrics.LoadMs = Since(m_loadStarted);
        Arrive();
    }
}

void JoinService::Arrive() noexcept
{
    const PlayerRecord* cpKept = m_world.ctx().at<SaveService>().GetRecords().Find(m_characterId);
    const PlayerRecord* cpCharacter = CharacterChoice::Applies(cpKept, m_brought ? &*m_brought : nullptr, m_hostWorld);
    if (!cpCharacter)
        return Fail("no_character");
    spdlog::info("JoinService: {} plays {} (level {}, {:016x}), {}", PlayerKey(), cpCharacter->Name, cpCharacter->Level, m_characterId,
                 cpCharacter == cpKept ? "the host's save's copy" : "this game's copy");
    PlayerRecord character = *cpCharacter;
    m_world.ctx().at<SaveService>().GetRecords().ApplyStorySpells(character);
    const auto cApplyStart = Clock::now();
    m_bridge.ApplyPlayer(character);
    m_bridge.ApplyKnowledge(character.Knowledge);
    m_metrics.ApplyMs = Since(cApplyStart);
    m_brought.reset();
    // This game's copy, or the host's without a place (it would stand on the save's player, the host's own spot).
    if (cpCharacter != cpKept || !character.HasPlace())
    {
        To(Step::kPlacing, JoinStatus::State::kCreatingCharacter);
        return;
    }
    JoinSession();
}

void JoinService::JoinSession() noexcept
{
    To(Step::kJoining, JoinStatus::State::kConnecting);
    m_reached = false;
    if (!m_world.GetTransport().Connect(m_endpoint))
        Fail("unreachable");
}

void JoinService::OnConnected(const ConnectedEvent&) noexcept
{
    m_createdCharacter.reset();
    // The character it joined as; a world of its own hosting alone joined nobody's.
    if (!m_world.IsHosting())
    {
        m_joinedCharacter = m_bridge.ReadPlayer();
        m_joinedCharacter->Knowledge = m_bridge.ReadKnowledge();
    }
    m_partyReload = false;
    if (m_step == Step::kReconnecting)
    {
        spdlog::info("JoinService: reconnected (try {})", m_tries);
        m_step = Step::kIdle;
        m_status = {};
        m_dispatcher.trigger(SessionNoticeEvent{"Reconnected to the host."});
        return;
    }
    // A new session: how the last one ended is over.
    if (m_step == Step::kIdle)
        m_status = {};
    if (m_step != Step::kJoining)
        return;
    m_metrics.Outcome = "joined";
    m_metrics.TotalMs = Since(m_joinStarted);
    spdlog::info("JoinService: joined in {:.0f} ms: wait {:.0f}, transfer {:.0f}, decode {:.0f}, write {:.0f}, load {:.0f}, character {:.0f}; {} bytes came for an image of {} ({})",
                 m_metrics.TotalMs, m_metrics.WaitForWorldMs, m_metrics.TransferMs, m_metrics.DecodeMs, m_metrics.WriteMs,
                 m_metrics.LoadMs, m_metrics.ApplyMs, m_metrics.PayloadBytes, m_metrics.WorldBytes,
                 m_metrics.FromStore ? "held here" : m_metrics.AgainstHeld ? "against a held save" : "whole");
    m_step = Step::kIdle;
    m_status = {};
}

void JoinService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    using enum DisconnectedEvent::Cause;
    if (m_world.GetSessionService().IsEnding())
        return;
    if (m_step == Step::kIdle)
    {
        if (acEvent.WasGuest && acEvent.Why == kHostLeft)
            m_world.GetSessionService().End("host_left");
        else if (acEvent.WasGuest && acEvent.Why == kKicked)
        {
            m_status = JoinRefusal::Ended("kicked");
            m_dispatcher.trigger(SessionNoticeEvent{m_status.Message});
            m_world.GetSessionService().End("kicked");
        }
        else if (acEvent.WasGuest && acEvent.Why == kLost)
            StartReconnect();
        return;
    }
    // The refusal's connection is deliberately closed before the bundled start runs.
    if (m_step == Step::kCreating && acEvent.Why == kLeft)
        return;
    // Loading runs with no connection (ours closed on purpose); between tries there is none; the picker has none.
    if (m_step == Step::kLoading || m_step == Step::kReconnectWait || m_step == Step::kChoosing)
        return;
    const JoinStatus& cTransport = m_world.GetTransport().GetJoinStatus();
    if (cTransport.Current == JoinStatus::State::kRefused)
        return Fail(cTransport);
    if (m_step == Step::kReconnecting)
        return Retry();
    Fail(m_reached || m_step == Step::kReceiving ? "lost_connection" : "unreachable");
}

void JoinService::StartReconnect() noexcept
{
    m_endpoint = m_world.GetTransport().GetEndpoint();
    m_brought.reset();
    m_tries = 0;
    spdlog::warn("JoinService: lost the host; reconnecting to {}", m_endpoint);
    m_dispatcher.trigger(SessionNoticeEvent{"Lost connection to the host. Reconnecting..."});
    To(Step::kReconnectWait, JoinStatus::State::kReconnecting);
}

void JoinService::Reconnect() noexcept
{
    ++m_tries;
    To(Step::kReconnecting, JoinStatus::State::kReconnecting);
    spdlog::info("JoinService: reconnecting, try {} of {}", m_tries, kReconnectTries);
    // A Steam session needs its tunnel again first; it dials through Redial.
    if (auto* pSteam = m_world.ctx().find<SteamService>(); pSteam && pSteam->Rejoin())
        return;
    if (!m_world.GetTransport().Connect(m_endpoint))
        Retry();
}

bool JoinService::Redial(const std::string& acEndpoint) noexcept
{
    return m_step == Step::kReconnecting && m_world.GetTransport().Connect(acEndpoint);
}

void JoinService::Retry() noexcept
{
    if (m_tries < kReconnectTries)
        return To(Step::kReconnectWait, JoinStatus::State::kReconnecting);
    spdlog::error("JoinService: couldn't reconnect after {} tries", m_tries);
    if (auto* pSteam = m_world.ctx().find<SteamService>())
        pSteam->EndRejoin();
    m_step = Step::kIdle;
    m_status = JoinRefusal::Ended("lost_connection");
    m_dispatcher.trigger(SessionNoticeEvent{"Couldn't reconnect to the host."});
    m_world.GetSessionService().End("lost_connection");
}

void JoinService::OnPartyReload(const NotifyPartyReload& acReload) noexcept
{
    m_metrics = {};
    m_metrics.Outcome = "party_reload";
    m_joinStarted = Clock::now();
    m_worldRequested = m_joinStarted;
    m_partyReload = true;
    m_endpoint = m_world.GetTransport().GetEndpoint();
    // The character as it joined, played in this world: the save's copy wins when it keeps one.
    if (!m_brought && m_joinedCharacter)
    {
        m_brought = m_joinedCharacter;
        m_brought->CharacterId = m_characterId;
        m_brought->LastWorld = m_hostWorld;
    }
    m_save = {};
    SaveStore::Check(m_bridge);
    m_metrics.HeldSaves = HeldSaves().size();
    To(Step::kReceiving, JoinStatus::State::kReceivingWorld);
    // A save the host sent ahead: nothing has to come.
    if (const auto cImage = SaveStore::Read(m_bridge, acReload.Save))
    {
        spdlog::info("JoinService: the host loads a save held here");
        m_metrics.FromStore = true;
        m_metrics.WorldBytes = cImage->size();
        SaveStore::Keep(m_bridge, acReload.Save, *cImage);
        return LoadImage(*cImage);
    }
    // The host learns what is held here, should it have counted on that save.
    SaveHeldRequest held;
    held.Saves = HeldSaves();
    m_world.GetTransport().Send(held);
}

void JoinService::OnGameLoadFailed(const GameLoadFailedEvent& acEvent) noexcept
{
    DropScratchSaves();
    if (m_step == Step::kLoading && acEvent.Name == kJoinSave)
        Fail("transfer_failed");
}
