#include <game/Game.h>
#include <game/Progress.h>
#include <utility>

namespace Coop
{
void Progress::Start(WorldId aWorld, Character aSelected, ProgressStamp aRevision)
{
    *this = {};
    m_world = aWorld;
    m_handled = aRevision;
    if (aSelected.sheet)
        m_practice = ExperienceOf(*aSelected.sheet);
    m_last = std::move(aSelected);
}

ProgressResult Progress::Capture(Game& aGame, ProgressPort& aPort, bool aHosting, uint64_t aNow,
                                 ProgressBoundary aBoundary)
{
    using enum ProgressResult;
    if (!m_last || aGame.World() != m_world)
        return Unavailable;
    auto& last = *m_last;
    if (!last.sheet)
        return Unavailable;
    const auto& file = *last.sheet;
    const auto revision = aPort.ProgressRevision();
    // Form.SetName need not mark the player base or close a menu. Reuse the copy sampler.
    // A menu checkpoint can be newer than the last actor read, even if the next read
    // sees the same name as before the menu. Compare fresh samples against the sheet.
    const auto sample = aGame.Actors().SampledName();
    const bool renamed = FreshName(sample.read, m_lastNameRead, sample.name, file.name);
    const auto& reported = m_reported ? *m_reported : file;
    const auto input = aHosting ? nullptr : aGame.ScriptInput();
    auto* checkpoint = input ? &input->checkpoint : nullptr;
    const bool accepting = aGame.AcceptingInput();
    auto actors = checkpoint && checkpoint->requested ? aGame.Actors().Status() : nullptr;
    const auto repair = checkpoint ? PlanRepair(checkpoint->requested, checkpoint->pendingReward,
                                                 actors ? std::optional{actors->local} : std::nullopt,
                                                 checkpoint->attempts)
                                   : RepairStep::None;
    if (repair == RepairStep::Cancel)
        checkpoint->requested.reset();
    const bool requested = repair == RepairStep::Read || repair == RepairStep::FinalRead;

    const ScriptViews views{file.personal.scripts, reported.personal.scripts, input && input->pendingFields,
                            requested && checkpoint->requested};
    if (checkpoint && checkpoint->reward)
    {
        auto reward = DecideScripts(std::move(m_scripts), views, *checkpoint->reward, ScriptRead::Reward);
        if (views.repair && !reward.sheet)
            checkpoint->requested.reset();
        m_scripts = std::move(reward.keep);
        checkpoint->reward.reset();
        m_lastScriptCheck = aNow;
    }
    const ProgressTrigger trigger{.renamed = renamed,
                                  .fields = ScriptCheckDue(aHosting, aNow, m_lastScriptCheck),
                                  .reward = aGame.NeedsRewardSheet(),
                                  .repair = accepting && requested && checkpoint->requested,
                                  .unavailable = m_unavailable.has_value(),
                                  .accepting = accepting};
    const auto work = NextProgress(m_handled, revision, aHosting, m_file, aBoundary, aNow, m_lastSkillRead, trigger);
    if (work == ProgressWork::RetryStore)
    {
        m_file = StoredProgress(aPort.Store(last), work);
        return m_file == ProgressFile::Saved ? Ready : WriteFailed;
    }
    if (work == ProgressWork::Idle || work == ProgressWork::Failed)
        return work == ProgressWork::Failed ? WriteFailed : Ready;
    if (!CanReadProgress(aBoundary, aNow, m_unavailable))
        return Unavailable;

    if (!requested)
        actors = aGame.Actors().Status();
    if (!actors || actors->world != m_world)
        return Unavailable;
    bool full = FullProgressRead(work, last.body, actors->local);
    const auto queue = [&](ScriptPlan aPlan) {
        m_scripts = std::move(aPlan.keep);
        if (!aPlan.rows.empty())
            input->pendingFields = ScriptFieldUpdate{last.id, actors->local, std::move(aPlan.rows)};
        return aPlan.sheet;
    };
    if (!full && trigger.fields)
    {
        m_lastScriptCheck = aNow;
        full = queue(DecideScripts(std::move(m_scripts), views, aPort.ReadScriptFields()));
    }
    if (!full && work == ProgressWork::Fields)
        return m_file == ProgressFile::Failed ? WriteFailed : Ready;
    if (!full)
    {
        const auto practice = aPort.ReadPractice();
        if (!practice)
        {
            m_unavailable = aNow;
            return Unavailable;
        }
        auto changes = ChangedSkills(m_practice, *practice);
        if (!changes.empty() && ValidPractice(changes))
        {
            aGame.ReportPractice(last.id, actors->local, std::move(changes));
            m_practice = *practice;
        }
        m_unavailable.reset();
        m_handled = revision;
        m_lastSkillRead = aNow;
        return Ready;
    }

    // The ordinary read backoff applies. A busy actor must not force full reads forever.
    if (trigger.repair)
    {
        ++checkpoint->attempts;
        if (repair == RepairStep::FinalRead)
            checkpoint->requested.reset();
    }
    auto seen = aPort.ReadProgress(last, actors->local, aHosting);
    if (!seen || !seen->sheet)
    {
        m_unavailable = aNow;
        return Unavailable;
    }
    auto& current = *seen;
    auto& sheet = *seen->sheet;
    if (!aHosting)
        RetainMissingQuests(sheet.personal.scripts, m_scripts.Latest(views));
    ProgressReports reports{m_scripts.sent ? &*m_scripts.sent : nullptr, &m_practice,
                                  trigger.reward || trigger.repair};
    const bool verify = VerifyProgressFile(aHosting, aBoundary);
    if (verify)
        reports.revisionChanged = revision != aPort.ProgressRevision();
    const auto plan = DecideProgress(last, reported, current, aHosting, m_file, aBoundary, reports);
    if (!plan)
    {
        m_unavailable = aNow;
        return Unavailable;
    }

    m_unavailable.reset();
    m_lastNameRead = sample.read;
    if (revision.skillUses != m_handled.skillUses)
        m_lastSkillRead = aNow;
    m_handled = revision;
    m_practice = ExperienceOf(sheet);
    // A successful earlier write cannot prove the file still exists when the guest leaves.
    const auto stored = verify && !plan->store ? std::optional{aPort.Stored(last)} : std::nullopt;
    const bool store = StoreProgress(*plan, stored);
    const auto read = trigger.fields && accepting && aBoundary == ProgressBoundary::Playing
                          ? ScriptRead::Sample
                          : ScriptRead::Checkpoint;
    const bool report = queue(DecideScripts(std::move(m_scripts), views, sheet.personal.scripts, read,
                                            {plan->report, store}));
    if (trigger.fields || report)
        m_lastScriptCheck = aNow;
    if (report)
    {
        aGame.ReportCharacter(last.id, current.body, sheet);
        m_scripts = {};
        m_reported.reset();
    }
    if (store)
    {
        if (!report && !m_reported)
            m_reported = std::move(last.sheet);
        current.receivedThrough = last.receivedThrough;
        last = std::move(current);
        m_file = StoredProgress(aPort.Store(last), work);
        return m_file == ProgressFile::Saved ? Ready : WriteFailed;
    }
    if (report && aHosting)
    {
        last.body = current.body;
        last.sheet = std::move(current.sheet);
    }
    else if (report)
        m_reported = std::move(current.sheet);
    return Ready;
}
} // namespace Coop
