#pragma once

#include <core/Listen.h>
#include "core/ConnectedEvent.h"
#include "core/DisconnectedEvent.h"
#include "core/JoinStatus.h"

#include <atomic>
#include <array>
#include <functional>
#include <string>
#include <vector>
#include <network/Client.h>
#include <Wire/Message.h>
#include <NoCopyMove.h>

struct UpdateEvent;
struct NotifyRecipes;
struct RequestMessage;
struct AuthenticationResponse;
struct NotifyMessage;

struct World;
class IPlayerBridge;
class IFormBridge;
class IWorldBridge;

struct HostNetwork;

using Net::Client;

/**
 * @brief Handles communication with the host.
 */
struct TransportService : Client
{
    TransportService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~TransportService() noexcept override = default;

    NO_COPY_MOVE(TransportService);

    bool Send(const RequestMessage& acMessage) const noexcept;

    /**
     * @brief Hosting: talks to the host's network in this process instead of over a socket.
     * Messages go straight to the host's rules; their replies are queued and handled on our next update.
     */
    void ConnectLocal(HostNetwork& aNetwork) noexcept;
    // Joins the session at acEndpoint (hides Client's: the join status follows it).
    bool Connect(const std::string& acEndpoint) noexcept; // NOLINT(bugprone-derived-method-shadowing-base-method): hidden on purpose
    // Both hide Client's: they cover the in-process connection too.
    [[nodiscard]] bool IsConnected() const noexcept; // NOLINT(bugprone-derived-method-shadowing-base-method): hidden on purpose
    [[nodiscard]] bool IsConnectedLocally() const noexcept { return m_pHostNetwork != nullptr; }
    // aWhy: why the session ends for this game (a Steam host lost is kLost: the join service reconnects).
    void Close(DisconnectedEvent::Cause aWhy = DisconnectedEvent::Cause::kLeft) noexcept;
    // Where the last Connect dialled.
    [[nodiscard]] const std::string& GetEndpoint() const noexcept { return m_endpoint; }
    /**
     * @brief The session's tick: the host's network's own when hosting, else our clock synchronized to it.
     */
    [[nodiscard]] uint64_t GetTick() const noexcept;

    void OnConsume(std::span<const uint8_t> aBytes) override;
    void OnConnected() override;
    void OnDisconnected(EDisconnectReason aReason) override;
    void OnUpdate() override;

    [[nodiscard]] bool IsOnline() const noexcept { return m_connected; }
    const uint32_t& GetLocalPlayerId() const noexcept { return m_localPlayerId; }
    // This game's player's name as the session knows it (its character's).
    [[nodiscard]] std::string GetLocalPlayerName() const noexcept;
    // The last attempt to join: under way, joined, or refused and why.
    [[nodiscard]] const JoinStatus& GetJoinStatus() const noexcept { return m_joinStatus; }
    // What a joining game tells the host about itself beside its install (JoinService), read as the request is sent.
    struct JoinOffer
    {
        std::string PlayerKey;
        uint64_t CharacterId{};
        bool WantsWorld{};
        bool HasCharacter{};
        bool Choosing{};
        std::vector<std::string> HeldSaves;
    };
    void SetJoinOffer(std::function<JoinOffer()> aOffer) noexcept { m_joinOffer = std::move(aOffer); }

protected:
    // Event handlers
    void HandleUpdate(const UpdateEvent& acEvent) noexcept;
    void HandleConnected(const ConnectedEvent& acEvent) noexcept;
    void HandleDisconnected(const DisconnectedEvent& acEvent) noexcept;

    // Packet handlers
    void HandleAuthenticationResponse(const AuthenticationResponse& acMessage) noexcept;
    // The host's recipes (NotifyRecipes), learned here.
    void HandleRecipes(const NotifyRecipes& acMessage) noexcept;

    // The recipes this game learned since it last told the host (RecipesRequest), sent before a message that may name one.
    void SendRecipes() const noexcept;
    void SendPacket(const RequestMessage& acMessage) const noexcept;

private:
    World& m_world;
    entt::dispatcher& m_dispatcher;
    IPlayerBridge& m_playerBridge;
    IFormBridge& m_formBridge;
    IWorldBridge& m_worldBridge;
    bool m_connected = false;
    HostNetwork* m_pHostNetwork{nullptr};
    std::vector<std::vector<uint8_t>> m_localInbox;
    uint32_t m_localPlayerId{};
    mutable size_t m_recipesSent{}; // the host has had this many of the book's recipes
    JoinStatus m_joinStatus;
    std::function<JoinOffer()> m_joinOffer;
    std::string m_endpoint;
    std::optional<DisconnectedEvent::Cause> m_closing; // set while Close runs: the cause it gives
    bool m_closingRoute{};                             // Close is ending the host's own in-process route

    std::vector<entt::scoped_connection> m_connections;
    std::array<std::function<void(std::unique_ptr<NotifyMessage>&)>, kNotifyOpcodeMax> m_messageHandlers;
};
