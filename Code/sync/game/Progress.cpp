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
    {
        m_sampledName = aSelected.sheet->name;
        m_practice = ExperienceOf(*aSelected.sheet);
    }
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
    const auto name = aGame.Actors().SampledName();
    const bool renamed = !name.empty() && name != m_sampledName;
    const auto work = NextProgress(m_handled, revision, aHosting, m_file, aBoundary, aNow, m_lastSkillRead, renamed);
    switch (work)
    {
    case ProgressWork::Idle:
        // One fallback read even when a refused award raised no progress event. If this
        // reader also fails, wait for an ordinary revision or save/exit boundary.
        if (!aGame.NeedsRewardSheet() || m_unavailable)
            return Ready;
        break;
    case ProgressWork::Failed:
        return WriteFailed;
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
    // Keep the observation across a potentially reentrant native read. Consume it only on success.
    const std::string capturedName(name);
    auto seen = aPort.ReadProgress(*m_last, actors->local, aHosting);
    const auto& reported = m_reported ? *m_reported : *m_last->sheet;
    const auto plan = seen ? DecideProgress(*m_last, reported, *seen, aHosting, m_file, aBoundary) : std::nullopt;
    // A concurrent event needs another read. A voluntary exit cannot rely on another frame.
    if (!plan || !seen || !seen->sheet ||
        (!aHosting && aBoundary == ProgressBoundary::Exit && revision != aPort.ProgressRevision()))
    {
        m_unavailable = aNow;
        return Unavailable;
    }

    m_unavailable.reset();
    if (!capturedName.empty())
        m_sampledName = capturedName;
    if (revision.skillUses != m_handled.skillUses)
        m_lastSkillRead = aNow;
    m_handled = revision;
    // A skill can return to its file value (reset or jail) after an intermediate XP report.
    const auto practice = ExperienceOf(*seen->sheet);
    const bool report = plan->report || practice != m_practice || aGame.NeedsRewardSheet();
    m_practice = practice;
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
