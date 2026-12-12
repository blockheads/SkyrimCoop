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
        camera.used = m_now;
        answer.Include(camera.answer);
    }
    return answer.Result();
}

bool SightCallbacks::Wait(uintptr_t aStack, uint32_t aId, SightQuestion aQuestion)
{
    std::lock_guard lock(m_lock);
    if (m_closed)
        return false;
    m_stacks.push_back({aStack, aId, aQuestion, m_now});
    m_waiting = true;
    return true;
}

void SightCallbacks::End(uintptr_t aStack)
{
    if (!Waiting())
        return;
    std::lock_guard lock(m_lock);
    std::erase_if(m_stacks, [&](const Stack& stack) { return stack.address == aStack; });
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
    if (camera.player != aSender || camera.expired || !AcceptSight(aSender, aPlayer, camera.check, aReply))
        return;
    // Reports on one reliable ticket are ordered. A game without the target cannot see it.
    camera.confirmed = true;
    camera.answer = aReply.ready && aReply.sees;
}

SightWork SightCallbacks::Refresh(const ScriptView& aView, uint64_t aNow)
{
    SightWork work;
    std::lock_guard lock(m_lock);
    m_now = aNow;
    std::erase_if(m_cameras, [&](const auto& row) {
        const auto& camera = row.second;
        const auto& check = camera.check;
        const auto member = std::ranges::find(aView.party, camera.player, &ScriptMember::player);
        const SightQuestion question{check.target, check.viewer};
        return member == aView.party.end() || !question.Asks(*member) || !question.Current(aView) ||
               (check.ticket != ActionId{} && SightIdle(aNow, camera.used));
    });
    for (auto& [_, camera] : m_cameras)
    {
        if (camera.check.ticket != ActionId{} && !camera.confirmed && SightTimedOut(aNow, camera.sent))
        {
            camera.expired = true;
            camera.answer = false;
        }
    }
    std::erase_if(m_stacks, [&](const Stack& stack) {
        // A waiting call already sampled its local viewer. A new viewer must not extend its deadline.
        const auto answer = Observe(aView, stack.question, false);
        if (!answer && !SightTimedOut(aNow, stack.since))
            return false;
        work.results.push_back({stack.id, answer.value_or(false)});
        return true;
    });
    m_waiting = !m_stacks.empty();
    for (auto& [_, camera] : m_cameras)
    {
        if (camera.check.ticket != ActionId{} && !RenewSight(aNow, camera.sent, camera.used))
            continue;
        camera.check.ticket = ActionId{++m_next};
        camera.sent = aNow;
        camera.confirmed = false;
        camera.expired = false;
        work.requests.push_back({camera.player, camera.check});
    }
    return work;
}

std::vector<SightResult> SightCallbacks::Close()
{
    std::vector<SightResult> results;
    std::lock_guard lock(m_lock);
    m_closed = true;
    results.reserve(m_stacks.size());
    for (const auto& stack : m_stacks)
        results.push_back({stack.id, false});
    m_stacks.clear();
    m_cameras.clear();
    m_waiting = false;
    return results;
}
} // namespace Coop
