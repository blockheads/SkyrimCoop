#pragma once
#include <core/GameLoop.h>
#include <core/Posted.h>
#include <core/Session.h>
#include <crime/CrimePort.h>
#include <crime/rules/Alarms.h>
#include <deque>

struct NotifyMessage;

namespace Coop
{
struct CrimeInput final : CrimeCallbacks
{
    void Alarm(Offence aAlarm) override
    {
        alarms.Post(aAlarm);
    }
    void Report(BountyLine aLine) override
    {
        lines.Post(aLine);
    }
    void Confiscate(Confiscation aOrder) override
    {
        confiscations.Post(std::move(aOrder));
    }
    void Paid(FinePaid aFine) override
    {
        fines.Post(std::move(aFine));
    }
    void Served(ServedTime aSentence) override
    {
        sentences.Post(aSentence);
    }
    // Native callbacks can arrive between the last frame and a save. Neither queue can be
    // drained by a worker. Once the frame takes them, HostCrime owns unfinished evidence.
    [[nodiscard]] bool BagChangesPending() const
    {
        return !fines.Empty() || !confiscations.Empty();
    }

    Posted<Offence> alarms;
    Posted<BountyLine> lines;
    Posted<Confiscation> confiscations;
    Posted<FinePaid> fines;
    Posted<ServedTime> sentences;
};

class HostCrime
{
  public:
    HostCrime(Session& aSession, CrimePort* apPort) : m_out(aSession), m_host(aSession.Local()), m_port(apPort)
    {
    }
    void Request(GameLoop, PlayerId aSender, const Offence& aAlarm, const ActorFacts& aPlayer,
                 const ActorFacts& aVictim);
    void TakenBy(GameLoop, const Taken& aTaken, ActorLife aPlayer);
    void Removed(GameLoop, ActorLife aPlayer, const HolderTarget& aHolder, HolderAction aAction, ItemId aOwner,
                 const Amount& aMoved);
    void Update(GameLoop, CrimeInput& aInput);
    [[nodiscard]] std::vector<SubjectId> Alarm(GameLoop, uint64_t aNow);
    void Collect(GameLoop, const Confiscation& aOrder, PlayerId aPlayer, ActorLife aBody, const Bag& aBag);
    struct Return
    {
        PlayerId player{};
        HolderTarget destination;
        Quantity due;
    };
    [[nodiscard]] const Return* Next(GameLoop) const
    {
        return m_evidence.empty() ? nullptr : &m_evidence.front();
    }
    void Returned(GameLoop, int32_t aCount);
    void Snapshot(GameLoop, PlayerId aPlayer);
    void Leave(GameLoop, PlayerId aPlayer);
    [[nodiscard]] bool Settled() const
    {
        return m_evidence.empty() && m_thefts.empty() && m_alarms.empty();
    }

  private:
    friend class Crime;
    struct History
    {
        uint64_t sequence{};
        uint32_t caught{};
    };
    void Observe(PartyCrime aState, CrimePort& aPort);
    HostOutput m_out;
    PlayerId m_host;
    CrimePort* m_port;
    std::optional<PartyCrime> m_state;
    std::map<PlayerId, History> m_last;
    std::vector<std::pair<PlayerId, Offence>> m_alarms;
    struct Receipt
    {
        PlayerId winner{};
        Theft theft;
        uint64_t until{};
    };
    std::map<SubjectId, Receipt> m_thefts;
    std::deque<Return> m_evidence;
};

class Crime
{
  public:
    Crime(Session& aSession, CrimePort* apPort) : m_session(aSession), m_port(apPort)
    {
    }
    void Update(GameLoop);
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    void BetweenFrames(GameLoop, const CopyView& aView, HostCrime* apHost, uint64_t aNow);
    void Shutdown(GameLoop);
    [[nodiscard]] bool Settled() const
    {
        return !m_input->BagChangesPending();
    }
    [[nodiscard]] CrimeInput& Input(GameLoop)
    {
        return *m_input;
    }

  private:
    Session& m_session;
    CrimePort* m_port;
    uint64_t m_sequence{}, m_nextRead{};
    std::shared_ptr<CrimeInput> m_input{std::make_shared<CrimeInput>()};
    std::optional<PartyCrime> m_state;
    std::vector<BountyLine> m_lines;
    std::vector<ServedTime> m_sentences;
    uint32_t m_caught{};
};
} // namespace Coop
