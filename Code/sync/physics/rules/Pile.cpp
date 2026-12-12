#include <algorithm>
#include <physics/rules/Pile.h>

namespace Coop
{
std::set<BodyId> ReadyPiles(const std::map<BodyId, PileMember>& aMembers, uint64_t aNow)
{
    std::map<BodyId, std::vector<BodyId>> links;
    for (const auto& [id, body] : aMembers)
        for (const auto other : body.contacts)
            if (other != id && aMembers.contains(other))
            {
                links[id].push_back(other);
                links[other].push_back(id);
            }

    std::set<BodyId> seen, ready;
    std::vector<BodyId> group;
    for (const auto& [id, _] : aMembers)
    {
        if (!seen.insert(id).second)
            continue;
        group.assign(1, id);
        uint64_t since{}, touched{};
        for (size_t i = 0; i < group.size(); ++i)
        {
            const auto& member = aMembers.at(group[i]);
            since = std::max(since, member.stillSince);
            touched = std::max(touched, member.touched);
            if (const auto it = links.find(group[i]); it != links.end())
                for (const auto other : it->second)
                    if (seen.insert(other).second)
                        group.push_back(other);
        }
        if (aNow < since || aNow - since < 1000)
            continue;
        // A leaning controller pushes every step. Keep refreshing, but only
        // for five seconds after the pile stopped sliding.
        if (touched && (touched > aNow || aNow - touched < 500) && aNow - since < 5000)
            continue;
        ready.insert(group.begin(), group.end());
    }
    return ready;
}
} // namespace Coop
