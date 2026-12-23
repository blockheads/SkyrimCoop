#pragma once
#include <Values/BodyMotion.h>
#include <Values/Followers.h>
#include <core/ActorTypes.h>
#include <death/DeathTypes.h>
#include <kill_moves/PairTypes.h>
#include <map>
#include <memory>
#include <network/ConnectionQuality.h>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string>
#include <vector>
#include <world/ObjectTypes.h>

namespace TestHarness
{
struct SessionRequest;
}
namespace Coop
{
class Motion;
struct Conversation;
struct InventoryView;
struct CopyView;
struct CopyWaits;
struct CombatLosses;
struct LandingCounts;
namespace LocalPlay
{
[[nodiscard]] bool Active();
[[nodiscard]] const Motion* CurrentMotion();
void BetweenFrames();

enum class PickMode
{
    Requested,   // session.txt names the source and optionally the character.
    Automatic,   // Bring the current character, or take the first menu choice.
    Interactive  // Wait for the player in the join panel.
};

[[nodiscard]] bool CanStart(bool aAllowMenu);
[[nodiscard]] uint16_t Host();
[[nodiscard]] bool Connect(const TestHarness::SessionRequest& aRequest, PickMode aMode = PickMode::Requested);
void ReadJoin(nlohmann::json& aGame);
void ReadTraffic(nlohmann::json& aGame);
[[nodiscard]] bool InSession();
[[nodiscard]] bool Creating();
[[nodiscard]] std::string Problem();
[[nodiscard]] bool Installed();
void Disconnect();
[[nodiscard]] bool Finish();
[[nodiscard]] bool Connecting();
[[nodiscard]] Conversation ConversationStatus();
[[nodiscard]] PartyFollower FollowerStatus(ActorLife aBody);
[[nodiscard]] DeathScreen ReadDeath();
[[nodiscard]] std::shared_ptr<const InventoryView> InventoryStatus();
[[nodiscard]] std::shared_ptr<const CopyView> ActorStatus();
struct QuestSnapshot
{
    uint64_t bytes{}, pages{}, records{}, withRoles{}, history{};
};
[[nodiscard]] QuestSnapshot ReadQuestSnapshot();
struct CopyProgress
{
    uint64_t samples{};
    uint64_t bytes{};
};
// Copies still hidden, each one shown at its deadline and each world this game loaded.
[[nodiscard]] nlohmann::json CopyWaitReport();
[[nodiscard]] CopyProgress SentMotion();
struct ObjectProgress
{
    ObjectCounts host;
    uint64_t statesSent{};
};
[[nodiscard]] ObjectProgress ReadObjects();
// The player this host's NotifyTaken gave a placed or dropped item to, this session.
[[nodiscard]] std::optional<PlayerId> TakenBy(SubjectId aObject);
struct PairProgress
{
    PairTotals totals;
    bool settled{};
    bool guestFall{};
    bool hostRest{};
};
[[nodiscard]] PairProgress ReadPair(ActorLife aVictim);
[[nodiscard]] std::optional<BodyTrack> ReadBody(BodyId aId);
// The running game's identity (a party load builds a new one), or null.
[[nodiscard]] const void* PlayingGame();
[[nodiscard]] bool PartyInCombat();
[[nodiscard]] CombatLosses LostCombatWork();
[[nodiscard]] LandingCounts SpellCounts();
[[nodiscard]] std::vector<GraphTime> Played();
[[nodiscard]] Net::WireTotals Totals();
[[nodiscard]] std::map<std::string, uint64_t> SentBytes();
} // namespace LocalPlay
} // namespace Coop
