#include <algorithm>
#include <scripts/SightCallbacks.h>
#include <scripts/rules/Sight.h>

namespace Coop
{
std::optional<bool> SightCallbacks::Read(const ScriptView& aView, SightQuestion aQuestion, bool aLocal)
{
    std::lock_guard lock(m_lock);
    return Observe(aView, aQuestion, aLocal);
}

std::optional<bool> SightCallbacks::Observe(const ScriptView& aView, SightQuestion aQuestion, bool aLocal)
{
    if (m_closed || aView.local != aView.host || !aQuestion.Current(aView))
        return aLocal;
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
        if (camera.player != member.player || camera.check.viewer != member.body)
            camera = Camera{member.player, {{}, member.body, aQuestion.target}};
        camera.used.reset(); // The next active frame dates this read.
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
    std::erase_if(m_stacks, [&](const Pending& wait) { return wait.stack.instance == aStack; });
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
    if (camera.player != aSender || !AcceptSight(aSender, aPlayer, camera.check, aReply))
        return;
    // Reports on one reliable ticket are ordered. A game without the target cannot see it.
    camera.answer = aReply.ready && aReply.sees;
}

SightWork SightCallbacks::Refresh(const ScriptView& aView, uint64_t aNow)
{
    SightWork work;
    std::lock_guard lock(m_lock);
    std::erase_if(m_cameras, [&](const auto& row) {
        const auto& camera = row.second;
        const auto& check = camera.check;
        const auto member = std::ranges::find(aView.party, camera.player, &ScriptMember::player);
        const SightQuestion question{check.target, check.viewer};
        return member == aView.party.end() || !question.Asks(*member) || !question.Current(aView) ||
               (check.ticket != ActionId{} && SightIdle(aNow, camera.sent));
    });
    // The VM can post after a long pause. Start each deadline on the first frame
    // that can ask the camera. A changed viewer must not extend it.
    for (auto& wait : m_stacks)
        if (!wait.since)
            wait.since = aNow;
    std::erase_if(m_stacks, [&](const Pending& wait) {
        // The call already sampled its local viewer. A timeout leaves the shared answer alone.
        const auto answer =
            SightTimedOut(aNow, *wait.since) ? std::optional{false} : Observe(aView, wait.question, false);
        if (!answer)
            return false;
        work.results.push_back({wait.stack, *answer});
        return true;
    });
    m_waiting = !m_stacks.empty();
    for (auto& [_, camera] : m_cameras)
    {
        if (!camera.used)
            camera.used = aNow;
        // Renew the same watch. A slow camera can still be answering the previous
        // request on the ordered channel when the next one goes out.
        if (camera.check.ticket == ActionId{})
            camera.check.ticket = ActionId{++m_next};
        else if (!RenewSight(aNow, camera.sent, *camera.used))
            continue;
        camera.sent = aNow;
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
    m_closed = aReplaced ? ScriptPost::Replaced : ScriptPost::Refused;
    if (!aReplaced)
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
