#pragma once
#include <atomic>
#include <core/GameLoop.h>
#include <core/Posted.h>
#include <core/Session.h>
#include <crime/CrimePort.h>
#include <crime/rules/Alarms.h>
#include <deque>
#include <variant>

struct NotifyMessage;

namespace Coop
{
enum class CharacterId : uint64_t;

struct CrimeInput final : CrimeCallbacks
{
    void Changed() override
    {
        dirty.store(true);
    }
    std::atomic<bool> dirty{true};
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
        confiscations.Post(aOrder);
    }
    void Paid(FinePaid aFine) override
    {
        fines.Post(std::move(aFine));
    }
    void Served(JailSentence aSentence) override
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
    Posted<JailSentence> sentences;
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
    [[nodiscard]] std::vector<JailSentence> Update(GameLoop, CrimeInput& aInput);
    void Alarm(GameLoop);
    void Collect(GameLoop, const Confiscation& aOrder, PlayerId aPlayer, CharacterId aCharacter, ActorLife aBody,
                 const Bag& aBag);
    [[nodiscard]] bool Returning(CharacterId aCharacter) const;
    struct Return
    {
        PlayerId player{};
        CharacterId character{};
        HolderTarget destination;
        Quantity due;
    };
    [[nodiscard]] const Return* Next(GameLoop) const
    {
        return m_evidence.empty() ? nullptr : &m_evidence.front();
    }
    void Returned(GameLoop, int32_t aRequested, int32_t aCount);
    void Snapshot(GameLoop, PlayerId aPlayer);
    void Leave(GameLoop, PlayerId aPlayer);
    [[nodiscard]] bool Settled() const
    {
        return m_evidence.empty() && m_alarms.empty();
    }

  private:
    friend class Crime;
    struct History
    {
        uint64_t sequence{};
        uint32_t caught{};
    };
    [[nodiscard]] bool Observe(PartyCrime aState);
    HostOutput m_out;
    PlayerId m_host;
    CrimePort* m_port;
    std::optional<PartyCrime> m_state;
    std::map<PlayerId, History> m_last;
    struct Proposal
    {
        PlayerId sender;
        Offence alarm;
    };
    std::vector<std::variant<Theft, Proposal>> m_alarms;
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
        return !m_input->BagChangesPending() && m_input->sentences.Empty();
    }
    [[nodiscard]] CrimeInput& Input(GameLoop)
    {
        return *m_input;
    }

  private:
    Session& m_session;
    CrimePort* m_port;
    uint64_t m_sequence{}, m_nextSight{};
    std::shared_ptr<CrimeInput> m_input{std::make_shared<CrimeInput>()};
    std::optional<PartyCrime> m_state;
    std::vector<BountyLine> m_lines;
    std::deque<ServedTime> m_sentences;
    uint32_t m_caught{};
};
} // namespace Coop
