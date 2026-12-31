#pragma once
#include <Values/StackKey.h>
#include <copy/CopyTypes.h>
#include <core/GameLoop.h>
#include <core/Session.h>
#include <holders/HolderTypes.h>
#include <map>
#include <memory>
#include <party/ActivityTypes.h>
#include <scripts/ScriptCallbacks.h>
#include <scripts/ScriptPort.h>

namespace Coop
{
// Only the bag is borrowed during frame publication.
struct ScriptProfile
{
    PlayerId player{};
    ActorLife body{};
    const Bag& bag;
    bool alive{true};
    bool travelling{};
    std::shared_ptr<const std::map<uint32_t, float>> counters;
};

class Scripts
{
  public:
    Scripts(Session& aSession, PlayerId aHost, ActorLife aLocal, ScriptPort* apPort);
    [[nodiscard]] std::shared_ptr<ScriptCallbacks> Input() const
    {
        return m_input;
    }
    void Publish(GameLoop, const CopyView& aView, std::span<const ActorSource> aSources,
                 std::span<const ScriptProfile> aProfiles, uint64_t aVersion, int64_t aGold);
    void Submit(GameLoop);
    void RequestStage(GameLoop, const ScriptAction& aRequest, bool aInTransit);
    void OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aView);
    [[nodiscard]] bool Present(GameLoop, const CopyView& aView, uint64_t aNow);
    void Leave(GameLoop, PlayerId aPlayer);
    void RequestPlacement(GameLoop, PlayerId aSender, const ScriptPlace& aRequest, uint64_t aNow);
    void Placements(GameLoop, const CopyView& aView, std::span<const ActorSource> aSources,
                    const ScriptObjects& aObjects, uint64_t aNow);
    void Sight(GameLoop, const CopyView& aView, uint64_t aNow);
    void Gifts(GameLoop, const CopyView* apActors);
    [[nodiscard]] std::optional<GiftOffer> GiftFor(GameLoop, PlayerId aPlayer) const;
    void RecordGift(GameLoop, PlayerId aPlayer, GiftProgress aProgress);
    void Stats(GameLoop, const CopyView& aView, uint64_t aNow);
    [[nodiscard]] StatKind AnswerStat(GameLoop, PlayerId aSender, const ActorFacts& aPlayer, const StatResult& aReply,
                                      uint64_t aNow);
    [[nodiscard]] bool Settled() const
    {
        return m_creations.empty() && m_waits.empty() && m_cleanup.empty();
    }
    void Shutdown(GameLoop, bool aReplaced);

  private:
    struct GuestStat
    {
        PlayerStat call;
        std::shared_ptr<StatCompletion> result;
        uint64_t started{};
    };
    void HearChanges(const CopyView& aView, std::span<const ScriptProfile> aProfiles, const ScriptView& aBefore,
                     const ScriptBalances& aAfter);
    void HostStats(uint64_t aNow);
    std::vector<GuestStat> m_stats;
    uint64_t m_lastStat{};
    struct HostPlacement
    {
        PlayerId sender{};
        ScriptPlace call;
        uint64_t started{};
        std::optional<CreatedReference> made;
        std::optional<ScriptPlaced> offered;
    };
    struct GuestPlacement
    {
        ActorLife player;
        uint64_t started{};
        std::optional<ScriptPlaced> answer;
    };
    [[nodiscard]] std::optional<ScriptPlaced> TryPlacement(HostPlacement& aEntry, const CopyView& aView,
                                                         std::span<const ActorSource> aSources,
                                                         const ScriptObjects& aObjects, uint64_t aNow);
    void ResolvePlacement(PlayerId aSender, const ScriptPlace& aRequest);
    void ReleasePlacement(const HostPlacement& aEntry, const ScriptObjects* apObjects);
    void FinishRequests(const CopyView& aView, std::span<const ActorSource> aSources, const ScriptObjects& aObjects,
                        uint64_t aNow);
    std::map<PlayerId, std::map<uint64_t, ScriptPlaced>> m_markers;
    std::vector<ObjectId> m_cleanup;
    std::vector<HostPlacement> m_creations;
    std::map<PlayerId, uint64_t> m_latest;
    std::map<uint64_t, GuestPlacement> m_waits;
    Session& m_session;
    ScriptPort* m_port;
    std::shared_ptr<ScriptCallbacks> m_input;
    struct PendingStage
    {
        ScriptAction order;
        bool inTransit{};
    };
    void PresentStages();
    std::vector<PendingStage> m_stages;
    std::vector<BodyCall> m_calls;
    std::optional<ScriptMenu> m_open;
    std::optional<uint64_t> m_waiting;
    std::map<SightKey, SightWatch> m_watches;
};
} // namespace Coop
