#pragma once

#include <core/Listen.h>
#include <NoCopyMove.h>
#include <core/JoinStatus.h>
#include <join/SaveList.h>
#include <join/SaveNames.h>
#include <join/SaveTransfer.h>
#include <Structs/CharacterSummary.h>
#include <Structs/PlayerRecord.h>

#include <optional>
#include <chrono>
#include <cstdint>
#include <string>

class IJoinBridge;
struct AuthenticationResponse;
struct ConnectedEvent;
struct DisconnectedEvent;
struct GameLoadedEvent;
struct NewGameEvent;
struct GameLoadFailedEvent;
struct NotifyPartyReload;
struct NotifySaveChunk;
struct NotifyCharacterChoices;
struct NotifySaveWaiting;
struct UpdateEvent;
struct World;

/**
 * @brief Joining a session (docs/design/join-flow.md, "As built"): the host's gate, the host's save received and
 * loaded, this player's character put on the save's player (the host's save's copy of it or this machine's,
 * CharacterChoice::Applies), then the usual join. Every game runs it; a front end (the join screen, a Steam invite, the harness)
 * starts it.
 */
struct JoinService
{
    // The names the two games' saves are written under.
    static constexpr const char* kJoinSave = SaveNames::kJoin;
    static constexpr const char* kTransferSave = SaveNames::kTransfer;
    static constexpr double kConnectSeconds = 20.0;
    static constexpr double kChunkSeconds = 30.0;
    static constexpr const char* kWaitingForSave = "The host's game can't save right now (a conversation or a menu is open). "
                                                   "Joining as soon as it can.";
    static constexpr double kLoadSeconds = 180.0;
    // A guest's session that drops: the same host again, this many times, each try this long at most.
    static constexpr int kReconnectTries = 3;
    static constexpr double kReconnectSeconds = 10.0;
    static constexpr double kRetrySeconds = 2.0;

    JoinService(World& aWorld, entt::dispatcher& aDispatcher, IJoinBridge& aBridge) noexcept;

    ~JoinService() noexcept = default;
    NO_COPY_MOVE(JoinService);

    struct Metrics
    {
        double CheckMs{}, CreationMs{}, WaitForWorldMs{}, TransferMs{}, DecodeMs{}, WriteMs{}, LoadMs{}, ApplyMs{}, TotalMs{};
        // The image's size, the bytes that came for it, their pieces, and the saves this game held when it asked.
        uint64_t WorldBytes{}, PayloadBytes{}, Chunks{}, HeldSaves{};
        bool AgainstHeld{}; // it came as its difference from a held save
        bool FromStore{};   // this game held it: nothing came
        std::string Outcome{"idle"};
    };
    [[nodiscard]] const Metrics& GetMetrics() const noexcept { return m_metrics; }

    // The saves this game's store holds, for the host to encode the next one against (the join request).
    [[nodiscard]] std::vector<std::string> HeldSaves() const noexcept;

    // Joins the session at acEndpoint from a game or the main menu; false when busy or in a session. aChoose: the player
    // picks its character after the host's gate (Choose), else the game's own, or at the main menu the picker's first.
    bool Join(const std::string& acEndpoint, bool aChoose = false) noexcept;
    // Choosing: plays the picker's row aIndex (GetStatus().Options); false when not choosing or no such row.
    bool Choose(size_t aIndex) noexcept;
    // Choosing: the player backed out of the join (the Steam lobby left too).
    void Decline() noexcept;
    // A terminal session exit; internal save loads never use this.
    void Cancel(const std::string& acReason) noexcept;
    // A join is under way, from connecting until it joined or failed (a reconnect too).
    [[nodiscard]] bool IsJoining() const noexcept { return m_step != Step::kIdle; }
    // Its player is in the bundled character start (no automatic hosting, even after a cancel).
    [[nodiscard]] bool IsCreatingCharacter() const noexcept { return m_creatingCharacter; }
    // Steam lost the host while the join's connection is closed for the character start.
    void CreationHostLost() noexcept;
    // Reconnecting through a Steam tunnel made again: dials it (SteamService); false when not reconnecting.
    bool Redial(const std::string& acEndpoint) noexcept;
    [[nodiscard]] bool IsReconnecting() const noexcept { return m_step == Step::kReconnectWait || m_step == Step::kReconnecting; }
    // The connection asks for the host's save (the transport's join request).
    [[nodiscard]] bool WantsWorld() const noexcept { return m_step == Step::kConnecting || m_step == Step::kChecking; }
    // It brings a character of its own (the join started in a game this player plays).
    [[nodiscard]] bool HasCharacter() const noexcept { return m_brought.has_value(); }
    // The connection asks the host for this player's characters first (the player picks one).
    [[nodiscard]] bool AsksCharacters() const noexcept { return m_choose && !m_chosen && WantsWorld(); }
    // This player's account: its Steam id in a Steam session, else its own id.
    [[nodiscard]] std::string PlayerKey() const noexcept;
    // The character this game plays in a session (PlayerRecord::CharacterId), made when the game's own first joins.
    [[nodiscard]] uint64_t CharacterId() const noexcept { return m_characterId; }
    // This game's world when it hosts: its player's id and the engine's character (docs/re/systems/save-game.md,
    // "As built"), and the world of the host it joined (AuthenticationResponse::World).
    [[nodiscard]] std::string WorldId() const noexcept;
    [[nodiscard]] const std::string& HostWorld() const noexcept { return m_hostWorld; }
    // The last join's state for whatever shows it: this service's, else the transport's.
    [[nodiscard]] const JoinStatus& GetStatus() const noexcept;

private:
    enum class Step : uint8_t
    {
        kIdle,
        kConnecting,
        kChecking,
        kCreating,
        kChoosing,  // the picker shows, no connection
        kReceiving,
        kLoading,
        kPlacing,
        kJoining,
        kReconnectWait, // until the next try
        kReconnecting,
    };

    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void OnAuthentication(const AuthenticationResponse& acResponse) noexcept;
    void OnSaveChunk(const NotifySaveChunk& acChunk) noexcept;
    void OnSaveWaiting(const NotifySaveWaiting& acNotice) noexcept;
    void OnCharacterChoices(const NotifyCharacterChoices& acChoices) noexcept;
    void OnConnected(const ConnectedEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnGameLoaded(const GameLoadedEvent&) noexcept;
    void OnNewGame(const NewGameEvent&) noexcept;
    // The scratch saves out of the engine's Saves folder (SaveNames::kScratch).
    void DropScratchSaves() noexcept;
    void OnGameLoadFailed(const GameLoadFailedEvent&) noexcept;
    // The host loaded a save or the party wiped: the save comes as a join's does, and this game loads it.
    void OnPartyReload(const NotifyPartyReload&) noexcept;

    void To(Step aStep, JoinStatus::State aState) noexcept;
    // The host's save is here (its image): written and loaded, with no connection meanwhile.
    void LoadImage(const std::string& acImage) noexcept;
    // The save is loaded: this player's character on its player, then the usual join to the same host.
    void Arrive() noexcept;
    void BeginCreation() noexcept;
    // The host's characters for this player came: the picker, or its one row at once.
    void OfferCharacters(const std::vector<CharacterSummary>& acKept) noexcept;
    // Connects to the host again with the character picked (or made).
    void ConnectAgain() noexcept;
    // This game's player is the character the join brings, a new one.
    [[nodiscard]] PlayerRecord ReadBrought() const noexcept;
    // This player's characters this machine keeps, the newest first.
    [[nodiscard]] std::vector<PlayerRecord> Mine() noexcept;
    void FinishCreation() noexcept;
    void JoinSession() noexcept;
    void Fail(const char* acpReason) noexcept;
    void Fail(JoinStatus aStatus) noexcept;
    // The session dropped: tries the same host again (SteamService's lobby, else the transport's endpoint).
    void StartReconnect() noexcept;
    void Reconnect() noexcept;
    // A try failed: the next one, or the session is over.
    void Retry() noexcept;

    World& m_world;
    entt::dispatcher& m_dispatcher;
    IJoinBridge& m_bridge;
    Step m_step{Step::kIdle};
    JoinStatus m_status;
    std::string m_endpoint;
    std::string m_playerKey; // fixed before creation, through both authentications
    uint64_t m_characterId{};
    std::string m_hostWorld;
    bool m_fromMainMenu{};
    bool m_choose{};    // the player picks its character
    bool m_pickFirst{}; // the picker's first row, at once
    bool m_chosen{};    // and has
    std::vector<PlayerRecord> m_mine; // this machine's characters, as the picker showed them
    bool m_creatingCharacter{};
    bool m_atMainMenu{};
    SaveList::Limit m_saveListLimit{SaveList::Limit::kAll};
    std::optional<PlayerRecord> m_createdCharacter; // survives a failed final join for retry
    bool m_partyReload{};
    std::optional<PlayerRecord> m_joinedCharacter;
    std::optional<PlayerRecord> m_brought; // the character of the game the join started in
    SaveTransfer::Assembly m_save;
    Metrics m_metrics;
    std::chrono::steady_clock::time_point m_joinStarted, m_transferStarted, m_loadStarted, m_worldRequested, m_creationStarted;
    double m_waited{}; // seconds in the current step, or since the last chunk
    bool m_reached{};  // the transport reached the host this attempt
    int m_tries{};     // reconnecting: the tries made
    std::vector<entt::scoped_connection> m_connections;
};
