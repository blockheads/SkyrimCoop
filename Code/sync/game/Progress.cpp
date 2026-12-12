#include <game/Game.h>
#include <game/Progress.h>
#include <join/rules/Personal.h>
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

const QuestStates& Progress::ReportedFields() const
{
    const auto& reported = m_reported ? *m_reported : *m_last->sheet;
    return m_sentScripts ? *m_sentScripts : reported.personal.scripts;
}

bool Progress::ReportFields(Game& aGame, ActorLife aBody, const QuestStates& aSeen)
{
    const auto& previous = ReportedFields();
    auto changes = ChangedScriptFields(previous, aSeen);
    if (!changes)
        return false;
    if (changes->empty())
    {
        // The guest can undo an edit after a bag write but before reporting it.
        // Keep this newer observation if the binding is busy at exit.
        if (m_fileNewer && !aSeen.empty())
        {
            const auto local = ChangedScriptFields(m_last->sheet->personal.scripts, aSeen);
            if (!local || !local->empty())
                m_fileNewer = false;
        }
        return true;
    }
    const auto input = aGame.ScriptInput();
    if (input->pendingFields)
        return false; // Two captures before submission need one complete checkpoint.
    if (!m_sentScripts)
        m_sentScripts = previous;
    if (Personal::ApplyScriptFields(&*m_sentScripts, *changes) != Personal::FieldResult::Updated)
        return false;
    input->pendingFields = ScriptFieldUpdate{m_last->id, aBody, std::move(*changes)};
    m_fileNewer = false;
    return true;
}

ProgressResult Progress::Capture(Game& aGame, ProgressPort& aPort, bool aHosting, uint64_t aNow,
                                 ProgressBoundary aBoundary)
{
    using enum ProgressResult;
    if (!m_last || !m_last->sheet || aGame.World() != m_world)
        return Unavailable;
    const auto revision = aPort.ProgressRevision();
    // Form.SetName need not mark the player base or close a menu. Reuse the copy sampler.
    // A menu checkpoint can be newer than the last actor read, even if the next read
    // sees the same name as before the menu. Compare fresh samples against the sheet.
    const auto sample = aGame.Actors().SampledName();
    const bool renamed = sample.read != m_lastNameRead && !sample.name.empty() && sample.name != m_last->sheet->name;
    const auto& reported = m_reported ? *m_reported : *m_last->sheet;
    const auto input = aHosting ? nullptr : aGame.ScriptInput();
    if (input && input->checkpoint.reward)
    {
        auto& rows = input->checkpoint.reward;
        RetainMissingQuests(*rows, ReportedFields());
        m_sentScripts = std::exchange(rows, {});
        m_fileNewer = false;
        m_lastScriptCheck = aNow;
    }
    const auto work = NextProgress(m_handled, revision, aHosting, m_file, aBoundary, aNow, m_lastSkillRead, renamed);
    const bool scriptsDue = ScriptCheckDue(aHosting, aNow, m_lastScriptCheck) && aGame.AcceptingInput();
    if (work == ProgressWork::RetryStore)
    {
        m_file = aPort.Store(*m_last) ? ProgressFile::Saved : ProgressFile::Failed;
        return m_file == ProgressFile::Saved ? Ready : WriteFailed;
    }
    const bool idle = work == ProgressWork::Idle || work == ProgressWork::Failed;
    // One fallback read even when a refused award raised no progress event.
    const bool reward = aGame.NeedsRewardSheet();
    const bool requested = input && input->checkpoint.requested && aGame.AcceptingInput();
    if (idle && !scriptsDue && !requested && (!reward || m_unavailable))
        return work == ProgressWork::Failed ? WriteFailed : Ready;
    if (!CanReadProgress(aBoundary, aNow, m_unavailable))
        return Unavailable;

    const auto actors = aGame.Actors().Status();
    if (!actors || actors->world != m_world)
        return Unavailable;
    const bool repair = requested && input->checkpoint.requested == actors->local;
    if (requested && !repair)
        input->checkpoint.requested.reset();
    bool full = work == ProgressWork::ReadHost || work == ProgressWork::ReadGuest || reward || repair ||
                actors->local != m_last->body;
    if (!full && !aGame.AcceptingInput())
        return Unavailable;
    if (!full && scriptsDue)
    {
        m_lastScriptCheck = aNow;
        auto fields = aPort.ReadScriptFields();
        if (m_fileNewer && !fields.empty())
            RetainMissingQuests(fields, m_last->sheet->personal.scripts);
        full = !ReportFields(aGame, actors->local, fields);
    }
    if (!full && idle)
        return work == ProgressWork::Failed ? WriteFailed : Ready;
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
            aGame.ReportPractice(m_last->id, actors->local, std::move(changes));
            m_practice = *practice;
        }
        m_unavailable.reset();
        m_handled = revision;
        m_lastSkillRead = aNow;
        return Ready;
    }

    // The ordinary read backoff applies. A busy actor must not force full reads forever.
    if (repair && ++input->checkpoint.attempts >= 3)
        input->checkpoint.requested.reset();
    auto seen = aPort.ReadProgress(*m_last, actors->local, aHosting);
    if (seen && seen->sheet && !aHosting)
        RetainMissingQuests(seen->sheet->personal.scripts,
                            m_fileNewer ? m_last->sheet->personal.scripts : ReportedFields());
    const auto plan = seen ? DecideProgress(*m_last, reported, *seen, aHosting, m_file, aBoundary,
                                            m_sentScripts ? &*m_sentScripts : nullptr)
                           : std::nullopt;
    // A concurrent event needs another read. A voluntary exit cannot rely on another frame.
    if (!plan || !seen || !seen->sheet ||
        (!aHosting && aBoundary == ProgressBoundary::Exit && revision != aPort.ProgressRevision()))
    {
        m_unavailable = aNow;
        return Unavailable;
    }

    m_unavailable.reset();
    m_lastNameRead = sample.read;
    if (revision.skillUses != m_handled.skillUses)
        m_lastSkillRead = aNow;
    m_handled = revision;
    // A skill can return to its file value (reset or jail) after an intermediate XP report.
    const auto practice = ExperienceOf(*seen->sheet);
    bool report = plan->report || practice != m_practice || reward || repair;
    if (!report && aBoundary == ProgressBoundary::Playing && scriptsDue)
        report = !ReportFields(aGame, seen->body, seen->sheet->personal.scripts);
    m_practice = practice;
    if (scriptsDue || report)
        m_lastScriptCheck = aNow;
    if (report)
    {
        aGame.ReportCharacter(m_last->id, seen->body, *seen->sheet);
        m_sentScripts.reset();
        m_reported.reset();
        m_fileNewer = false;
    }
    // A successful earlier write cannot prove the file still exists when the guest leaves.
    if (plan->store || (!aHosting && aBoundary == ProgressBoundary::Exit && !aPort.Stored(*m_last)))
    {
        if (!report && !m_reported)
            m_reported = std::move(m_last->sheet);
        m_fileNewer = !report && seen->sheet->personal.scripts != ReportedFields();
        seen->receivedThrough = m_last->receivedThrough;
        m_last = std::move(seen);
        m_file = aPort.Store(*m_last) ? ProgressFile::Saved : ProgressFile::Retry;
        return m_file == ProgressFile::Saved ? Ready : WriteFailed;
    }
    if (report && aHosting)
    {
        m_last->body = seen->body;
        m_last->sheet = std::move(seen->sheet);
    }
    else if (report)
        m_reported = std::move(seen->sheet);
    return Ready;
}
} // namespace Coop
