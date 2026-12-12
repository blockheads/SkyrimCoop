#pragma once
#include <atomic>
#include <copy/CopyPort.h>
#include <copy/rules/Population.h>
#include <copy/rules/Representation.h>
#include <core/GameLoop.h>
#include <core/Posted.h>
#include <map>
#include <memory>
#include <span>

struct NotifyMessage;
namespace Coop
{
class Session;
class Copies
{
  public:
    Copies(Session& aSession, PlayerId aHost, ActorLife aLocal, CopyPort* apPort);
    void Report(ActorReport aReport, const Tracking& aTracking = {});
    void RetireNpc(ActorLife aBody);

    // Callback threads use one pinned view and post the registration they observed.
    [[nodiscard]] std::shared_ptr<const CopyView> Status() const
    {
        return m_published.load();
    }
    [[nodiscard]] bool Allow(const ActorKey& aActor, bool aNpc, Activity aActivity) const;
    void Changed(const ActorKey& aPrevious, std::optional<ActorKey> aReplacement = {});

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
    void Capture(GameLoop, uint64_t aNow, const Looks& aLooks = {});
    [[nodiscard]] std::span<const ActorSource> Sources(GameLoop) const
    {
        return m_sources;
    }
    [[nodiscard]] std::span<const ActorSource> Teammates(GameLoop) const
    {
        return m_teammates;
    }
    void Update(GameLoop);
    void BetweenFrames(GameLoop, std::span<const ActorLife> aRetained, std::span<const ActorLife> aPaired,
                       std::span<const ActorLife> aCasters = {});
    void Publish(GameLoop);

  private:
    void Discover(const Looks& aLooks);
    void Apply(ActorLife aBody, const ActorReport* apTarget, const std::optional<ActorKey>& aBinding);

    struct Result
    {
        ActorLife body;
        BuildStep attempted{};
        std::optional<NativeActor> after;
        std::optional<ActorKey> before;
    };
    Session& m_session;
    CopyPort* m_pPort;
    CopyView m_view;
    std::atomic<std::shared_ptr<const CopyView>> m_published{std::make_shared<const CopyView>(m_view)};
    Posted<RegistrationChange> m_changes;
    std::map<SubjectId, ActorKey> m_blockedRemoval;
    // A step names the write awaiting readback. An empty entry requests fresh work.
    std::map<SubjectId, std::optional<BuildStep>> m_pending;
    std::vector<std::pair<ActorLife, std::optional<ActorKey>>> m_retiring;
    std::vector<Result> m_results;
    std::optional<ActorReport> m_report;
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
