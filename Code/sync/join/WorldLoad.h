#pragma once
#include <core/Posted.h>
#include <core/Session.h>
#include <join/AdmissionTypes.h>
#include <join/Images.h>
#include <join/Installation.h>

namespace Coop
{
struct TransferStats
{
    size_t ahead{};
    size_t aheadBytes{};
    size_t aheadDropped{};
    size_t superseded{};
    size_t deferred{};
    size_t payloadBytes{};
    bool fromStore{};
    bool againstHeld{};
    bool retried{};
};

struct LoadJob
{
    SaveKey key;
    WorldId destination{};
    NativeSave files;
    WorldSave records;
    CharacterRoster roster;
};

// Survives replacement of the live world. Never retain a Session across that boundary.
class WorldLoad
{
  public:
    WorldLoad(WorldId aInitial, bool aHost, ActorLife aBody, SavePort* apPort, PlacementPort* apPlacement,
              SaveLibrary& aLibrary)
        : m_used{aInitial}, m_host(aHost), m_body(aBody), m_port(apPort), m_placement(apPlacement), m_library(aLibrary)
    {
    }
    [[nodiscard]] bool Paused() const;
    [[nodiscard]] bool CanEnter(WorldId aWorld) const;
    [[nodiscard]] bool CanFollow(const Session& aSession, const Reload& aOrder, ActorLife aLocal) const;
    [[nodiscard]] LoadResult Result() const
    {
        return m_loading;
    }
    [[nodiscard]] const EntryStatus& Entry() const
    {
        return m_entry;
    }
    [[nodiscard]] bool Request(Session& aSession, WorldId aNext, NativeSave aFiles, const CharacterRoster& aPlaying,
                               ReloadContext aContext = {});
    void Receive(Session& aSession, const EntryStatus& aStatus);
    void Receive(Session& aSession, const NotifySaveChunk& aChunk);
    void Observe(LoadObservation aObservation)
    {
        m_observations.Post(aObservation);
    }
    [[nodiscard]] std::optional<LoadJob> Complete(Session& aSession);
    [[nodiscard]] std::optional<BagInstall> BetweenFrames(Session& aSession, uint64_t aNow);
    void Depart(Session& aSession);
    [[nodiscard]] std::vector<Packet> Outgoing(Session& aSession, uint64_t aNow);
    void Replaced(WorldId aWorld);
    void Begin(Session& aSession, const std::optional<GuestChoice>& aChoice);
    void AwaitImage(Session& aSession, ActorLife aBody);
    [[nodiscard]] const TransferStats& Transfer() const
    {
        return m_stats;
    }
    void Install(Character aSelected, uint64_t aNow);
    [[nodiscard]] std::string_view Problem() const
    {
        return m_problem;
    }
    void Finish(Session& aSession, bool aSettled);
    void Fail()
    {
        m_loading = LoadResult::Failed;
    }

  private:
    void Offer(Session& aSession);
    void Respond(Session& aSession, EntryPhase aPhase);
    std::set<WorldId> m_used;
    bool m_host;
    ActorLife m_body;
    std::optional<GuestChoice> m_choice;
    SavePort* m_port;
    PlacementPort* m_placement;
    std::vector<Packet> m_departing;
    Posted<LoadObservation> m_observations;
    std::optional<LoadJob> m_load;
    LoadResult m_loading{LoadResult::Playing};
    EntryStatus m_entry;
    std::optional<uint64_t> m_lastReport;
    struct Prefetch
    {
        PendingImage result;
        SharedImage base;
        size_t bytes{};
    };
    Prefetch m_prefetch;
    void ReceiveAhead(const NotifySaveChunk& aChunk);
    void FinishAhead(Session& aSession);
    void ReceiveImage(Session& aSession, const SaveTransfer::Stream& aStream);
    SaveLibrary& m_library;
    TransferStats m_stats;
    SaveTransfer::Assembly m_assembly;
    std::optional<Installation> m_install;
    bool m_clearFade{};
    std::string m_problem;
};
} // namespace Coop
