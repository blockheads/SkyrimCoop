#include <algorithm>
#include <scripts/SightCallbacks.h>
#include <scripts/rules/Sight.h>
#include <utility>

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
        const auto it = std::ranges::find_if(m_cameras, [&](const Camera& c) {
            return c.player == member.player && c.check.viewer == member.body && c.check.target == aQuestion.target;
        });
        if (it == m_cameras.end())
        {
            m_cameras.push_back({member.player, {{}, member.body, aQuestion.target}, {}, 0, m_now});
            answer.Include({});
        }
        else
        {
            it->used = m_now;
            it->usedSinceCheck = true;
            answer.Include(it->answer);
        }
    }
    return answer.Result();
}

bool SightCallbacks::Wait(uintptr_t aStack, uint32_t aId, SightQuestion aQuestion)
{
    std::lock_guard lock(m_lock);
    if (m_closed)
        return false;
    m_stacks.push_back({aStack, aId, aQuestion});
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
    for (auto& camera : m_cameras)
        if (camera.player == aSender && camera.requested && AcceptSight(aSender, aPlayer, camera.check, aReply))
        {
            if (aReply.ready)
                camera.answer = aReply.sees;
            camera.requested = false;
            return;
        }
}

SightWork SightCallbacks::Refresh(const ScriptView& aView, uint64_t aNow)
{
    SightWork work;
    std::lock_guard lock(m_lock);
    m_now = aNow;
    std::erase_if(m_stacks, [&](const Stack& stack) {
        // A waiting call already sampled its local viewer and got no.
        const auto answer = Observe(aView, stack.question, false);
        if (answer)
            work.results.push_back({stack.id, *answer});
        return answer.has_value();
    });
    m_waiting = !m_stacks.empty();
    std::erase_if(m_cameras, [&](const Camera& camera) {
        const auto& check = camera.check;
        const auto member = std::ranges::find(aView.party, camera.player, &ScriptMember::player);
        if (member == aView.party.end() || member->body != check.viewer || !member->alive ||
            !SightQuestion{check.target}.Current(aView))
            return true;
        return camera.check.ticket != ActionId{} && aNow > camera.used && aNow - camera.used > 10000;
    });
    for (auto& camera : m_cameras)
    {
        if (!camera.usedSinceCheck ||
            (camera.check.ticket != ActionId{} && !AskAgain(aNow, camera.sent, camera.requested)))
            continue;
        if (!camera.requested)
            camera.check.ticket = ActionId{++m_next};
        camera.requested = true;
        camera.usedSinceCheck = false;
        camera.sent = aNow;
        work.requests.push_back({camera.player, camera.check});
    }
    if (m_cameras.empty())
        std::erase_if(m_paused, [&](const Paused& p) { return aNow > p.used && aNow - p.used > 10000; });
    return work;
}

std::vector<SightResult> SightCallbacks::Close()
{
    std::vector<SightResult> results;
    std::lock_guard lock(m_lock);
    m_closed = true;
    for (const auto& stack : m_stacks)
        results.push_back({stack.id, false});
    m_stacks.clear();
    m_waiting = false;
    return results;
}

ConditionPass SightCallbacks::Begin(const ConditionKey& aKey)
{
    std::lock_guard lock(m_lock);
    const auto it = std::ranges::find(m_paused, aKey, &Paused::key);
    if (it == m_paused.end())
        return {};
    ConditionPass pass{std::move(it->pass.prefix)};
    m_paused.erase(it);
    return pass;
}

void SightCallbacks::Defer(const ConditionKey& aKey, ConditionPass aPass)
{
    std::lock_guard lock(m_lock);
    m_paused.push_back({aKey, std::move(aPass), m_now});
}
} // namespace Coop
