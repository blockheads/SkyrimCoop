#include <Play/Progress.h>
#include <Play/Storage.h>
#include <Play/Travelers.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Creation.h>
#include <adapters/Saves/Progress.h>
#include <game/Game.h>
#include <join/Installation.h>
#include <utility>

namespace Coop::Runtime
{
void Progress::Start(Character aSelected)
{
    Stop();
    m_handled = Native::ProgressRevision();
    m_last = std::move(aSelected);
}

void Progress::Stop()
{
    m_last.reset();
    m_reported.reset();
    m_file = ProgressFile::New;
    m_boundary = ProgressBoundary::Playing;
}

bool Progress::Capture(Game& aGame, Travelers& aTravelers, bool aHosting, ProgressBoundary aBoundary)
{
    if (!m_last || !m_last->sheet)
        return false;
    if (aBoundary != ProgressBoundary::Playing)
        m_boundary = aBoundary;
    const auto revision = Native::ProgressRevision();
    const auto work = NextProgress(m_handled, revision, aHosting, m_file, m_boundary);
    switch (work)
    {
    case ProgressWork::Idle:
        return true;
    case ProgressWork::Failed:
        return false;
    case ProgressWork::RetryStore:
        m_file = aTravelers.Store(*m_last) ? ProgressFile::Saved : ProgressFile::Failed;
        return m_file == ProgressFile::Saved;
    case ProgressWork::ReadHost:
    case ProgressWork::ReadGuest:
        break;
    }

    const auto actors = aGame.Actors().Status();
    if (!actors || actors->world != aGame.World() || Native::Creation::RaceMenu())
        return false;

    std::optional<Character> seen;
    if (work == ProgressWork::ReadGuest)
    {
        seen = aTravelers.CapturePlayer(m_last->account, m_last->id, m_last->lastWorld, actors->local);
        if (!seen)
            return false;
        seen->receivedThrough = m_last->receivedThrough;
    }
    else
    {
        if (Native::ReadingItems())
            return false;
        seen.emplace();
        seen->body = actors->local;
        seen->sheet = ReadCharacter(Saves().Player()).sheet;
    }

    const auto& reported = m_reported ? *m_reported : *m_last->sheet;
    const auto plan = DecideProgress(*m_last, reported, *seen, aHosting, m_file, m_boundary);
    if (!plan || !seen->sheet)
        return false;

    m_handled = revision;
    m_boundary = ProgressBoundary::Playing;
    if (plan->report)
    {
        aGame.ReportCharacter(m_last->id, seen->body, *seen->sheet);
        m_reported.reset();
    }
    if (plan->store)
    {
        if (!plan->report && !m_reported)
            m_reported = std::move(m_last->sheet);
        m_last = std::move(seen);
        m_file = aTravelers.Store(*m_last) ? ProgressFile::Saved : ProgressFile::Retry;
        return m_file == ProgressFile::Saved;
    }
    if (plan->report)
    {
        m_last->body = seen->body;
        m_last->sheet = std::move(seen->sheet);
    }
    return true;
}
} // namespace Coop::Runtime
