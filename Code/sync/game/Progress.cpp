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
    if (!m_last || !m_last->sheet || aGame.World() != m_world)
        return Unavailable;
    const auto revision = aPort.ProgressRevision();
    // Form.SetName need not mark the player base or close a menu. Reuse the copy sampler.
    // A menu checkpoint can be newer than the last actor read, even if the next read
    // sees the same name as before the menu. Compare fresh samples against the sheet.
    const auto sample = aGame.Actors().SampledName();
    const bool renamed = sample.read != m_lastNameRead && !sample.name.empty() && sample.name != m_last->sheet->name;
    const auto& reported = m_reported ? *m_reported : *m_last->sheet;
    const auto work = NextProgress(m_handled, revision, aHosting, m_file, aBoundary, aNow, m_lastSkillRead, renamed);
    const bool scriptsDue = ScriptCheckDue(aHosting, aNow, m_lastScriptCheck);
    switch (work)
    {
    case ProgressWork::Idle:
        // One fallback read even when a refused award raised no progress event.
        if (aGame.NeedsRewardSheet() && !m_unavailable)
            break;
        [[fallthrough]];
    case ProgressWork::Failed: {
        const auto result = work == ProgressWork::Failed ? WriteFailed : Ready;
        if (!scriptsDue || !aGame.AcceptingInput())
            return result;
        m_lastScriptCheck = aNow;
        if (!ChangedScriptFields(reported.personal.scripts, aPort.ReadScriptFields()))
            return result;
        break;
    }
    case ProgressWork::RetryStore:
        m_file = aPort.Store(*m_last) ? ProgressFile::Saved : ProgressFile::Failed;
        return m_file == ProgressFile::Saved ? Ready : WriteFailed;
    case ProgressWork::Practice:
    case ProgressWork::ReadHost:
    case ProgressWork::ReadGuest:
        break;
    }
    if (!CanReadProgress(aBoundary, aNow, m_unavailable))
        return Unavailable;

    const auto actors = aGame.Actors().Status();
    if (!actors || actors->world != m_world)
        return Unavailable;
    if (work == ProgressWork::Practice && !aGame.NeedsRewardSheet())
    {
        if (!aGame.AcceptingInput())
            return Unavailable;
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
    auto seen = aPort.ReadProgress(*m_last, actors->local, aHosting);
    const auto plan = seen ? DecideProgress(*m_last, reported, *seen, aHosting, m_file, aBoundary, scriptsDue)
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
    const bool report = plan->report || practice != m_practice || aGame.NeedsRewardSheet();
    m_practice = practice;
    if (scriptsDue || report)
        m_lastScriptCheck = aNow;
    if (report)
    {
        aGame.ReportCharacter(m_last->id, seen->body, *seen->sheet);
        m_reported.reset();
    }
    // A successful earlier write cannot prove the file still exists when the guest leaves.
    if (plan->store || (!aHosting && aBoundary == ProgressBoundary::Exit && !aPort.Stored(*m_last)))
    {
        if (!report && !m_reported)
            m_reported = std::move(m_last->sheet);
        seen->receivedThrough = m_last->receivedThrough;
        m_last = std::move(seen);
        m_file = aPort.Store(*m_last) ? ProgressFile::Saved : ProgressFile::Retry;
        return m_file == ProgressFile::Saved ? Ready : WriteFailed;
    }
    if (report)
    {
        m_last->body = seen->body;
        m_last->sheet = std::move(seen->sheet);
    }
    return Ready;
}
} // namespace Coop
