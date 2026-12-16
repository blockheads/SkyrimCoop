#include <scripts/SightCallbacks.h>
#include <scripts/rules/Sight.h>
#include <scripts/rules/Waits.h>

namespace Coop
{
std::optional<bool> SightCallbacks::Read(const ScriptView& aView, SightQuestion aQuestion, bool aLocal)
{
    std::lock_guard lock(m_lock);
    return Observe(aView, aQuestion, aLocal);
}

std::optional<bool> SightCallbacks::Observe(const ScriptView& aView, SightQuestion aQuestion, bool aLocal)
{
    if (const auto local = LocalSight(aView, aQuestion, aLocal, m_closed))
        return local;
    SightAnswer answer;
    for (const auto& member : aView.party)
    {
        if (!aQuestion.Asks(member))
            continue;
        if (member.player == aView.local)
        {
            answer.Include(aLocal);
            continue;
        }
        auto& camera = m_cameras[{member.body, aQuestion.target}];
        camera = ReadCamera(camera, member, aQuestion.target);
        answer.Include(camera.answer);
    }
    return answer.Result();
}

ScriptPost SightCallbacks::Wait(WaitingStack aStack, SightQuestion aQuestion)
{
    std::lock_guard lock(m_lock);
    if (m_closed)
        return *m_closed;
    if (!aStack.number || !aStack.instance || !aStack.vm)
        return ScriptPost::Refused;
    m_stacks.push_back({aStack, aQuestion, std::nullopt});
    m_waiting = true;
    return ScriptPost::Queued;
}

void SightCallbacks::End(uintptr_t aStack)
{
    if (!Waiting())
        return;
    std::lock_guard lock(m_lock);
    std::erase_if(m_stacks, [&](const SightPending& wait) { return EndedStack{aStack}.Forget(wait.stack); });
    m_waiting = !m_stacks.empty();
}

bool SightCallbacks::Waiting() const
{
    return m_waiting.load();
}

void SightCallbacks::Report(PlayerId aSender, const ActorFacts& aPlayer, const SightReport& aReply)
{
    std::lock_guard lock(m_lock);
    const auto it = m_cameras.find({aReply.check.viewer, aReply.check.target});
    if (it == m_cameras.end())
        return;
    auto& camera = it->second;
    if (const auto answer = CameraAnswer(camera, aSender, aPlayer, aReply))
        camera.answer = answer;
}

SightWork SightCallbacks::Refresh(const ScriptView& aView, uint64_t aNow)
{
    SightWork work;
    std::lock_guard lock(m_lock);
    std::erase_if(m_cameras, [&](const auto& row) { return !RetainCamera(row.second, aView, aNow); });
    auto pending = m_stacks.begin();
    for (auto& wait : m_stacks)
    {
        const auto deadline = AwaitSight(wait.since, aNow);
        wait.since = deadline.since;
        const auto answer = deadline.answer ? deadline.answer : Observe(aView, wait.question, false);
        if (answer)
            work.results.push_back({wait.stack, *answer});
        else
            *pending++ = wait;
    }
    m_stacks.erase(pending, m_stacks.end());
    m_waiting = !m_stacks.empty();
    for (auto& [_, camera] : m_cameras)
    {
        const auto plan = PollCamera(camera, aNow, ActionId{m_next + 1});
        camera = plan.camera;
        if (plan.issue)
            ++m_next;
        if (plan.send)
            work.requests.push_back({camera.player, camera.check});
    }
    return work;
}

std::vector<SightResult> SightCallbacks::Close(bool aReplaced)
{
    std::vector<SightResult> results;
    std::lock_guard lock(m_lock);
    if (m_closed)
        return {};
    const auto plan = CloseScriptWorld(aReplaced);
    m_closed = plan.closed;
    if (plan.resume)
    {
        results.reserve(m_stacks.size());
        for (const auto& wait : m_stacks)
            results.push_back({wait.stack, false});
    }
    m_stacks.clear();
    m_cameras.clear();
    m_waiting = false;
    return results;
}
} // namespace Coop
