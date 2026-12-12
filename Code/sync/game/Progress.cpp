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
    m_last = std::move(aSelected);
}

ProgressResult Progress::Capture(Game& aGame, ProgressPort& aPort, bool aHosting, uint64_t aNow,
                                 ProgressBoundary aBoundary)
{
    using enum ProgressResult;
    if (!m_last || !m_last->sheet || aGame.World() != m_world)
        return Unavailable;
    const auto revision = aPort.ProgressRevision();
    switch (NextProgress(m_handled, revision, aHosting, m_file, aBoundary, aNow, m_lastSkillRead))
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
    case ProgressWork::ReadHost:
    case ProgressWork::ReadGuest:
        break;
    }
    if (!CanReadProgress(aBoundary, aNow, m_unavailable))
        return Unavailable;

    const auto actors = aGame.Actors().Status();
    if (!actors || actors->world != m_world)
        return Unavailable;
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
    if (revision.skillUses != m_handled.skillUses)
        m_lastSkillRead = aNow;
    m_handled = revision;
    const bool report = plan->report || aGame.NeedsRewardSheet();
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
