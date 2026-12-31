#pragma once
#include <Values/GraphPlayback.h>
#include <atomic>
#include <copy/CopyPort.h>
#include <copy/rules/Population.h>
#include <copy/rules/Representation.h>
#include <core/GameLoop.h>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

struct NotifyMessage;
namespace Coop
{
class Session;
class Copies
{
  public:
    Copies(Session& aSession, PlayerId aHost, ActorLife aLocal, CopyPort* apPort);
    // Between frames, before the host has echoed this game's own report.
    struct NameSample
    {
        uint64_t read{};
        std::string_view name;
    };
    [[nodiscard]] NameSample SampledName() const
    {
        if (!m_report || m_report->body != m_view.local)
            return {};
        return {m_playerReads, m_report->looks.name};
    }
    void Report(const ActorReport& aReport);
    void RetireNpc(ActorLife aBody, const NpcDeparture& aDeparture = {});

    // Callback threads read a pinned view. Only the frame thread receives registration changes.
    [[nodiscard]] std::shared_ptr<const CopyView> Status() const
    {
        return m_published.load();
    }
    void Changed(const RegistrationChange& aChange);

    void Unpublish(GameLoop)
    {
        m_published.store(nullptr);
    }
    template <class Present> void Play(GameLoop, const Present& aPresent) const
    {
        for (const auto& [id, row] : m_view.actors)
            if (row.binding && AllowActivity(&m_view, *row.binding, !row.record.player, Activity::Render))
                aPresent(PlaybackActor(*row.binding), row.record.owner);
    }
    [[nodiscard]] const CopyView& View(GameLoop) const
    {
        return m_view;
    }
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    using SeatId = std::function<ObjectId(uint32_t)>;
    void Capture(GameLoop, uint64_t aNow, const Looks& aLooks, const SeatId& aId);
    // This game has told the host that its own actor died. The record may not say so yet.
    [[nodiscard]] bool ToldDeath(GameLoop, ActorLife aBody) const;
    void Furniture(GameLoop, const std::function<ObjectAddress(ObjectId)>& aResolve);
    [[nodiscard]] std::span<const ActorSource> Sources(GameLoop) const
    {
        return m_sources;
    }
    [[nodiscard]] std::span<const ActorSource> Teammates(GameLoop) const
    {
        return m_teammates;
    }
    void Update(GameLoop, uint64_t aNow);
    // aElsewhere: the owner reports from a place this game has not loaded.
    void BetweenFrames(GameLoop, std::span<const ActorLife> aRetained, std::span<const ActorLife> aPaired,
                       std::span<const ActorLife> aCasters, const std::function<bool(const ActorLife&)>& aElsewhere);
    void Publish(GameLoop);
    [[nodiscard]] bool WaitingToShow(GameLoop) const
    {
        return !m_unseen.empty();
    }
    [[nodiscard]] bool WaitingToShow(GameLoop, SubjectId aActor) const
    {
        return m_unseen.contains(aActor);
    }
    [[nodiscard]] CopyWaits Waiting() const
    {
        return {m_unseen.size(), m_unseen.empty() ? 0 : m_oldest, m_drawCorrections};
    }
    // Every copy this world showed at its deadline, oldest first.
    [[nodiscard]] std::span<const LateReveal> Late() const
    {
        return m_late;
    }
    void Reveal(GameLoop, uint64_t aNow, std::span<const GraphTime> aPlayed,
                const std::function<bool(const ActorKey&)>& aPositioned,
                const std::function<bool(const ActorLife&)>& aElsewhere);

  private:
    void Discover(const Looks& aLooks, const SeatId& aId);
    // The record of an actor this game runs, null for any other.
    [[nodiscard]] const Representation* Owned(const ActorSource& aSource) const;
    void ReadValues();
    void ShowValues(std::span<const ActorLife> aPaired);
    void SyncFactions(std::span<const ActorLife> aPaired);
    struct Membership
    {
        std::vector<FactionRank> ranks;
        std::optional<ActorKey> installed;
    };
    std::map<SubjectId, Membership> m_factions;
    std::map<SubjectId, ActorFactions> m_sentFactions;
    void Apply(ActorLife aBody, const ActorReport* apTarget, const std::optional<ActorKey>& aBinding,
               const NpcDeparture& aDeparture = {});

    struct Result
    {
        ActorLife body;
        BuildStep attempted{};
        std::optional<NativeActor> after;
        std::optional<ActorKey> before;
    };
    void Built(const Result& aResult);
    void Registered(const RegistrationChange& aChange);
    void Bind(Representation& aRow, const std::optional<ActorKey>& aBinding, bool aReady);
    Session& m_session;
    CopyPort* m_pPort;
    CopyView m_view;
    std::atomic<std::shared_ptr<const CopyView>> m_published{std::make_shared<const CopyView>(m_view)};
    std::vector<RegistrationChange> m_changes;
    std::map<SubjectId, ActorKey> m_blockedRemoval;
    // Only new models wait. An ordinary outfit or value change never hides a live actor.
    std::map<SubjectId, FirstFrameClock> m_unseen;
    uint64_t m_now{};
    std::map<SubjectId, BuildRetry> m_retries;
    uint64_t m_oldest{};
    std::vector<LateReveal> m_late;
    uint64_t m_drawCorrections{};
    struct Pose
    {
        GraphStreamId stream;
        uint64_t tick{};
        std::optional<uint64_t> due; // What playback had reached at the first completed job.
    };
    std::map<SubjectId, Pose> m_poses;
    // A step names the write awaiting readback. An empty entry requests fresh work.
    std::map<SubjectId, std::optional<BuildStep>> m_pending;
    struct Retirement
    {
        ActorLife body;
        std::optional<ActorKey> binding;
        NpcDeparture departure;
    };
    std::vector<Retirement> m_retiring;
    std::vector<Result> m_results;
    struct CopyValues
    {
        std::optional<ActorKey> installed;
        Attributes all;
        AttributeMask pending;
    };
    std::map<SubjectId, CopyValues> m_values;
    struct ValueRead
    {
        AttributeMask mask;
        bool skipDefaults{};
    };
    std::map<SubjectId, ValueRead> m_reads;
    struct AppliedSeat
    {
        ActorKey key;
        ObjectAddress furniture;
        uintptr_t model{}, controller{};
        FurnitureWork work{};
        BipedState biped;
        bool operator==(const AppliedSeat&) const = default;
    };
    std::map<SubjectId, AppliedSeat> m_seated;
    std::optional<ActorReport> m_report;
    uint64_t m_playerReads{};
    std::map<SubjectId, Resident> m_residents;
    std::vector<ActorSource> m_sources;
    std::vector<ActorSource> m_teammates;
    enum class Population : uint8_t
    {
        Waiting,
        Adopting,
        Active
    };
    Population m_population{};
    uint64_t m_nextRead{};
    bool m_dirty{};
};
} // namespace Coop
