#include <physics/BodyGroupTypes.h>

namespace Coop::BodyGroups
{
bool IsMoving(uint32_t aGroup) noexcept
{
    return aGroup >= kMovingFirst && aGroup <= kMovingLast;
}

uint16_t MovingGroups::Take(uint16_t aOwn)
{
    if (aOwn)
        if (const auto it = m_groups.find(aOwn); it != m_groups.end())
        {
            ++m_users[it->second];
            return it->second;
        }
    if (InUse() == kMovingLast - kMovingFirst + 1)
        return aOwn; // A full pool keeps native filters for new bodies.
    for (;;)
    {
        const uint16_t cGroup = m_next;
        m_next = m_next == kMovingLast ? kMovingFirst : static_cast<uint16_t>(m_next + 1);
        if (m_users.contains(cGroup))
            continue;
        m_users[cGroup] = 1;
        if (aOwn)
        {
            m_groups[aOwn] = cGroup;
            m_owners[cGroup] = aOwn;
        }
        return cGroup;
    }
}

void MovingGroups::Give(uint16_t aMoving)
{
    const auto it = m_users.find(aMoving);
    if (it == m_users.end() || --it->second > 0)
        return;
    m_users.erase(it);
    if (const auto cOwner = m_owners.find(aMoving); cOwner != m_owners.end())
    {
        m_groups.erase(cOwner->second);
        m_owners.erase(cOwner);
    }
}

std::size_t MovingGroups::InUse() const noexcept
{
    return m_users.size();
}

void MovingGroups::Clear() noexcept
{
    m_groups.clear();
    m_owners.clear();
    m_users.clear();
    m_next = kMovingFirst;
}

namespace
{
// Loose objects' layers (CommonLibSSE-NG COL_LAYER): clutter, weapon, props, small and large debris, large clutter.
constexpr bool IsLoose(uint32_t aLayer) noexcept
{
    return aLayer == 4 || aLayer == 5 || aLayer == 10 || aLayer == 19 || aLayer == 20 || aLayer == 29;
}

} // namespace

// Whether a body this game starts to move gets the moving group now: it changes what the body meets only against a
// played one (Decide), and writing it makes Havok redo the body's agents (77794), dropping its contacts for a step.
bool WritesMoving(bool aAnyPlayed) noexcept
{
    return aAnyPlayed;
}

// Two filter infos (layer in the low 7 bits, group in the high 16). A played body meets the world, characters and
// what this game moves; not other played bodies (their owner's game settled those), and not a loose object nobody
// moves: its owner's game never hit that one, or it would be moving too.
Meet Decide(uint32_t aFilterA, uint32_t aFilterB) noexcept
{
    // A dead player's held weapon shares the bones' group. Keep its noncollidable layer
    // even against another moving or played body.
    constexpr uint32_t nonCollidable = 15;
    if ((aFilterA & 0x7F) == nonCollidable || (aFilterB & 0x7F) == nonCollidable)
        return Meet::kEngine;
    const uint32_t cGroupA = aFilterA >> 16, cGroupB = aFilterB >> 16;
    const bool cPlayedA = cGroupA == kPlayed, cPlayedB = cGroupB == kPlayed;
    const bool cMovingA = IsMoving(cGroupA), cMovingB = IsMoving(cGroupB);
    if (cMovingA && cMovingB)
        return cGroupA == cGroupB ? Meet::kEngine : Meet::kCollide; // one group: as the engine kept them, apart
    if (!cPlayedA && !cPlayedB)
        return Meet::kEngine;
    if (cPlayedA && cPlayedB)
        return Meet::kPass;
    if (cMovingA || cMovingB)
        return Meet::kCollide;
    return IsLoose((cPlayedA ? aFilterB : aFilterA) & 0x7F) ? Meet::kPass : Meet::kEngine;
}
} // namespace Coop::BodyGroups
