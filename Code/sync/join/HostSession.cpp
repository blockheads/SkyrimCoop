#include <join/HostSession.h>

#include <core/HostNetwork.h>
#include <core/HostRouter.h>
#include <characters/HostCharacters.h>
#include <join/HostJoinGame.h>
#include <core/HostPlayers.h>
#include <join/HostSaveTransfer.h>
#include <core/JoinRefusal.h>

#include <BuildVersion.h>
#include <Messages/AuthenticationRequest.h>
#include <Messages/AuthenticationResponse.h>
#include <Messages/JoinMessages.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifyPlayerJoined.h>
#include <Messages/NotifyPlayerLeft.h>
#include <Messages/NotifySettingsChange.h>
#include <Structs/LoadOrder.h>

HostSession::HostSession(HostRouter& aRouter, HostNetwork& aNetwork, HostPlayers& aPlayers, HostCharacters& aCharacters,
                         HostSaveTransfer& aTransfer, const HostJoinGame& acGame) noexcept
    : m_network(aNetwork)
    , m_players(aPlayers)
    , m_characters(aCharacters)
    , m_transfer(aTransfer)
    , m_game(acGame)
{
    aRouter.On(*this, &HostSession::OnAuthentication);
}

void HostSession::OnDifficultyChange(uint32_t aDifficulty) const noexcept
{
    // Not before the host's own player is in: "everyone but the host" would include it.
    const ConnectionId_t cHost = m_players.Host();
    if (!cHost)
        return;
    NotifySettingsChange notify;
    notify.Difficulty = aDifficulty;
    m_players.SendToOthers(notify, cHost);
}

void HostSession::OnAuthentication(const AuthenticationRequest& acRequest, ConnectionId_t aSender) noexcept
{
    using enum AuthenticationResponse::ResponseType;

    if (m_players.IsPlayer(aSender))
    {
        spdlog::warn("HostSession: {:x} asked to join again", aSender);
        return;
    }

    AuthenticationResponse response;
    response.Version = BuildCommit();
    response.Game = m_game.Versions;
    if (m_game.WorldId)
        response.World = m_game.WorldId();
    const auto refuse = [&](AuthenticationResponse::ResponseType aReason) {
        response.Type = aReason;
        m_network.Send(aSender, response);
        m_network.Kick(aSender);
        // A session event, for the host's chat.
        NotifyChatMessageBroadcast line;
        line.MessageType = kSystemMessage;
        line.ChatMessage = JoinRefusal::ForHost(aReason, acRequest, {BuildCommit(), m_game.Versions, m_game.Plugins}).c_str();
        if (const ConnectionId_t cHost = m_players.Host())
            m_network.Send(cHost, line);
    };

    if (acRequest.Version != BuildCommit())
    {
        spdlog::info("HostSession: {:x} '{}' runs build {}, the host {}: refused", aSender, acRequest.Username.c_str(),
                     acRequest.Version.c_str(), BuildCommit());
        return refuse(kWrongVersion);
    }
    if (acRequest.Game != m_game.Versions)
    {
        spdlog::info("HostSession: {:x} '{}' runs Skyrim {} with SKSE {}, the host Skyrim {} with SKSE {}: refused", aSender,
                     acRequest.Username.c_str(), GameVersions::Format(acRequest.Game.Runtime), GameVersions::Format(acRequest.Game.Skse),
                     GameVersions::Format(m_game.Versions.Runtime), GameVersions::Format(m_game.Versions.Skse));
        return refuse(kWrongGame);
    }
    if (const auto cDifferences = CompareLoadOrders(m_game.Plugins, acRequest.UserMods); !cDifferences.empty())
    {
        spdlog::info("HostSession: {:x} '{}' loads other plugins ({} differences): refused", aSender, acRequest.Username.c_str(), cDifferences.size());
        response.UserMods = m_game.Plugins;
        return refuse(kModsMismatch);
    }
    if (m_players.Count() >= cMaxPlayers)
    {
        spdlog::info("HostSession: {:x} '{}' found the session full: refused", aSender, acRequest.Username.c_str());
        return refuse(kSessionFull);
    }

    // A character id is its account's; a new one only while the player keeps fewer than the most.
    const auto cAccount = acRequest.CharacterId && m_game.RecordAccount ? m_game.RecordAccount(acRequest.CharacterId) : std::nullopt;
    if (!acRequest.Choosing && acRequest.CharacterId && (cAccount ? *cAccount != acRequest.PlayerKey
                                                                  : m_game.CharactersOf && m_game.CharactersOf(acRequest.PlayerKey).size() >= CharacterSummary::kMaxCharacters))
    {
        spdlog::info("HostSession: {:x} '{}' joins as {:016x}, {}: refused", aSender, acRequest.PlayerKey, acRequest.CharacterId,
                     cAccount ? "another player's character" : "a new character past the most it keeps");
        return refuse(kNoCharacter);
    }
    m_transfer.SetHeld(aSender, acRequest.HeldSaves);
    if (acRequest.WantsWorld && acRequest.Choosing)
    {
        // The player picks first, then joins again as that character.
        NotifyCharacterChoices choices;
        if (m_game.CharactersOf)
            choices.Characters = m_game.CharactersOf(acRequest.PlayerKey);
        spdlog::info("HostSession: {:x} '{}' chooses its character ({} kept)", aSender, acRequest.PlayerKey, choices.Characters.size());
        m_network.Send(aSender, choices);
        m_network.Kick(aSender);
        return;
    }
    if (acRequest.WantsWorld)
    {
        const bool cKnown = cAccount.has_value();
        if (!cKnown && !acRequest.HasCharacter)
        {
            spdlog::info("HostSession: {:x} '{}' has no character in the host's save and brings none: refused", aSender, acRequest.PlayerKey);
            return refuse(kNoCharacter);
        }
        spdlog::info("HostSession: {:x} '{}' joins as {:016x} ({}): the host's save follows", aSender, acRequest.PlayerKey, acRequest.CharacterId,
                     cKnown ? "the host's save keeps its character" : "it brings its character");
        m_network.NameConnection(aSender, acRequest.Username);
        response.Type = kWorldFollows;
        m_network.Send(aSender, response);
        m_transfer.Want(aSender);
        return;
    }

    m_network.NameConnection(aSender, acRequest.Username);
    response.Type = kAccepted;
    response.PlayerId = m_players.Add(aSender, acRequest.Username, acRequest.Level, aSender == m_network.HostConnection(), acRequest.PlayerKey,
                                      acRequest.CharacterId);
    response.CharacterId = m_characters.ReservePlayerCharacter(aSender);
    response.Difficulty = m_game.ReadDifficulty();
    m_network.Send(aSender, response);
    Announce(aSender);
}

void HostSession::Announce(ConnectionId_t aNewcomer) const noexcept
{
    const auto joined = [](const HostPlayers::Player& acPlayer) {
        NotifyPlayerJoined notify;
        notify.PlayerId = acPlayer.Id;
        notify.Username = acPlayer.Name;
        notify.Level = acPlayer.Level;
        notify.IsHost = acPlayer.IsHost;
        return notify;
    };
    auto newcomer = joined(*m_players.Find(aNewcomer));
    newcomer.Arrived = true;
    m_players.ForEach([&](ConnectionId_t aConnection, const HostPlayers::Player& acPlayer) {
        if (aConnection == aNewcomer)
            return;
        m_network.Send(aNewcomer, joined(acPlayer));
        m_network.Send(aConnection, newcomer);
    });
}

void HostSession::OnPlayerLeft(ConnectionId_t aPlayer) const noexcept
{
    const auto* cpPlayer = m_players.Find(aPlayer);
    if (!cpPlayer)
        return;
    NotifyPlayerLeft notify;
    notify.PlayerId = cpPlayer->Id;
    notify.Username = cpPlayer->Name;
    m_players.SendToOthers(notify, aPlayer);
}

