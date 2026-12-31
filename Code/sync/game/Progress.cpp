#include <game/Game.h>
#include <game/Progress.h>
#include <utility>

namespace Coop
{
// One capture: what is known, where it reads, and what asked for it.
struct Progress::Reading
{
    Game& game;
    ProgressPort& port;
    Character& last;
    const CharacterSheet& reported;
    ScriptCallbacks* input{}; // none on the host
    ScriptViews views;
    ProgressTrigger trigger;
    ProgressStamp revision;
    ProgressBoundary boundary{};
    ActorLife local;
    uint64_t name{};
    uint64_t now{};
    bool hosting{};
};

void Progress::Start(WorldId aWorld, Character aSelected, ProgressStamp aRevision)
{
    *this = {};
    m_world = aWorld;
    m_handled = aRevision;
    if (aSelected.sheet)
        m_practice = ExperienceOf(*aSelected.sheet);
    m_last = std::move(aSelected);
}

// The ordinary read backoff applies until a read succeeds.
ProgressResult Progress::Defer(uint64_t aNow)
{
    m_unavailable = aNow;
    return ProgressResult::Unavailable;
}

ProgressResult Progress::Store(ProgressPort& aPort, const Character& aLast, ProgressFile aFailed)
{
    m_file = aPort.Store(aLast) ? ProgressFile::Saved : aFailed;
    return m_file == ProgressFile::Saved ? ProgressResult::Ready : ProgressResult::WriteFailed;
}

// The skills alone, between full reads.
ProgressResult Progress::SamplePractice(const Reading& aRead)
{
    const auto practice = aRead.port.ReadPractice();
    if (!practice)
        return Defer(aRead.now);
    auto changes = ChangedSkills(m_practice, *practice);
    if (!changes.empty() && ValidPractice(changes))
    {
        aRead.game.ReportPractice(aRead.last.id, aRead.local, std::move(changes));
        m_practice = *practice;
    }
    m_unavailable.reset();
    m_handled = aRead.revision;
    m_lastSkillRead = aRead.now;
    return ProgressResult::Ready;
}

// Queue the changed script rows. Whether the whole sheet has to be sent.
bool Progress::Queue(ScriptPlan aPlan, const Reading& aRead)
{
    m_scripts = std::move(aPlan.keep);
    if (!aPlan.rows.empty())
        aRead.input->pendingFields = ScriptFieldUpdate{aRead.last.id, aRead.local, std::move(aPlan.rows)};
    return aPlan.sheet;
}

void Progress::TakeReward(ScriptCheckpoint& aCheckpoint, const ScriptViews& aViews, uint64_t aNow)
{
    if (!aCheckpoint.reward)
        return;
    auto reward = DecideScripts(std::move(m_scripts), aViews, *aCheckpoint.reward, ScriptRead::Reward);
    if (aViews.repair && !reward.sheet)
        aCheckpoint.requested.reset();
    m_scripts = std::move(reward.keep);
    aCheckpoint.reward.reset();
    m_lastScriptCheck = aNow;
}

// In the file, or in memory until the next write.
ProgressResult Progress::Keep(const Reading& aRead, Character aCurrent, ProgressPlan aPlan)
{
    auto& last = aRead.last;
    if (aPlan.store)
    {
        if (!aPlan.report && !m_reported)
            m_reported = std::move(last.sheet);
        aCurrent.receivedThrough = last.receivedThrough;
        last = std::move(aCurrent);
        return Store(aRead.port, last, ProgressFile::Retry);
    }
    if (aPlan.report && aRead.hosting)
    {
        last.body = aCurrent.body;
        last.sheet = std::move(aCurrent.sheet);
    }
    else if (aPlan.report)
        m_reported = std::move(aCurrent.sheet);
    return ProgressResult::Ready;
}

ProgressResult Progress::ReadSheet(const Reading& aRead)
{
    const auto& last = aRead.last;
    auto seen = aRead.port.ReadProgress(last, aRead.local, aRead.hosting);
    if (!seen || !seen->sheet)
        return Defer(aRead.now);
    auto& sheet = *seen->sheet;
    if (!aRead.hosting)
        RetainMissingQuests(sheet.personal.scripts, m_scripts.Latest(aRead.views));
    const ProgressReports reports{m_scripts.sent ? &*m_scripts.sent : nullptr, &m_practice,
                                  aRead.trigger.reward || aRead.trigger.repair};
    const auto plan = DecideProgress(last, aRead.reported, *seen, aRead.hosting, m_file, aRead.boundary, reports);
    // A concurrent event needs another read. A voluntary exit cannot rely on another frame.
    const bool leaving = !aRead.hosting && aRead.boundary == ProgressBoundary::Exit;
    if (!plan || (leaving && aRead.revision != aRead.port.ProgressRevision()))
        return Defer(aRead.now);

    m_unavailable.reset();
    m_lastNameRead = aRead.name;
    if (aRead.revision.skillUses != m_handled.skillUses)
        m_lastSkillRead = aRead.now;
    m_handled = aRead.revision;
    m_practice = ExperienceOf(sheet);
    // A successful earlier write cannot prove the file still exists when the guest leaves.
    const bool store = plan->store || (leaving && !aRead.port.Stored(last));
    const bool sample = aRead.trigger.fields && aRead.trigger.accepting && aRead.boundary == ProgressBoundary::Playing;
    const bool report =
        Queue(DecideScripts(std::move(m_scripts), aRead.views, sheet.personal.scripts,
                            sample ? ScriptRead::Sample : ScriptRead::Checkpoint, {plan->report, store}),
              aRead);
    if (aRead.trigger.fields || report)
        m_lastScriptCheck = aRead.now;
    if (report)
    {
        aRead.game.ReportCharacter(last.id, seen->body, sheet);
        m_scripts = {};
        m_reported.reset();
    }
    return Keep(aRead, std::move(*seen), {report, store});
}

ProgressResult Progress::Capture(Game& aGame, ProgressPort& aPort, bool aHosting, uint64_t aNow,
                                 ProgressBoundary aBoundary)
{
    using enum ProgressResult;
    if (!m_last || !m_last->sheet || aGame.World() != m_world)
        return Unavailable;
    auto& last = *m_last;
    const auto& file = *last.sheet;
    const auto& reported = m_reported ? *m_reported : file;
    const auto revision = aPort.ProgressRevision();
    // Form.SetName need not mark the player base or close a menu. Reuse the copy sampler.
    // A menu checkpoint can be newer than the last actor read, even if the next read
    // sees the same name as before the menu. Compare fresh samples against the sheet.
    const auto sample = aGame.Actors().SampledName();
    const bool renamed = sample.read != m_lastNameRead && !sample.name.empty() && sample.name != file.name;
    const auto input = aHosting ? nullptr : aGame.ScriptInput();
    ScriptCheckpoint none;
    auto& checkpoint = input ? input->checkpoint : none;
    const auto repair = [&] { return checkpoint.requested && !checkpoint.pendingReward; };
    const auto actors = aGame.Actors().Status();
    if (repair() && actors && checkpoint.requested != actors->local)
        checkpoint.requested.reset();

    const ScriptViews views{file.personal.scripts, reported.personal.scripts, input && input->pendingFields,
                            repair()};
    TakeReward(checkpoint, views, aNow);
    const bool accepting = aGame.AcceptingInput();
    const ProgressTrigger trigger{.renamed = renamed,
                                  .fields = ScriptCheckDue(aHosting, aNow, m_lastScriptCheck),
                                  .reward = aGame.NeedsRewardSheet(),
                                  .repair = accepting && repair(),
                                  .unavailable = m_unavailable.has_value(),
                                  .accepting = accepting};
    const auto work = NextProgress(m_handled, revision, aHosting, m_file, aBoundary, aNow, m_lastSkillRead, trigger);
    if (work == ProgressWork::RetryStore)
        return Store(aPort, last, ProgressFile::Failed);
    if (work == ProgressWork::Idle || work == ProgressWork::Failed)
        return work == ProgressWork::Failed ? WriteFailed : Ready;
    if (!CanReadProgress(aBoundary, aNow, m_unavailable) || !actors || actors->world != m_world)
        return Unavailable;

    const Reading read{aGame,    aPort,     last,          reported,    input.get(), views,   trigger,
                       revision, aBoundary, actors->local, sample.read, aNow,        aHosting};
    bool full = FullProgressRead(work, last.body, read.local);
    if (!full && trigger.fields)
    {
        m_lastScriptCheck = aNow;
        full = Queue(DecideScripts(std::move(m_scripts), views, aPort.ReadScriptFields()), read);
    }
    if (!full && work == ProgressWork::Fields)
        return m_file == ProgressFile::Failed ? WriteFailed : Ready;
    if (!full)
        return SamplePractice(read);

    // The ordinary read backoff applies. A busy actor must not force full reads forever.
    if (trigger.repair && ++checkpoint.attempts >= 3)
        checkpoint.requested.reset();
    return ReadSheet(read);
}
} // namespace Coop
