#include <algorithm>
#include <scripts/rules/Publication.h>

namespace Coop
{
namespace
{
std::optional<ActorKey> Binding(const CopyView& aView, const ScriptProfile& aProfile)
{
    const auto it = aView.actors.find(aProfile.body.actor);
    if (it == aView.actors.end() || !it->second.binding || it->second.binding->body != aProfile.body ||
        !it->second.record.player || it->second.record.owner != aProfile.player)
        return {};
    return it->second.binding;
}

std::optional<ScriptChange> NetChange(const ScriptCause& aCause, ItemId aItem, int64_t aAmount)
{
    if (!aAmount || aAmount > INT32_MAX || aAmount < -INT32_MAX)
        return {};
    return ScriptChange{aCause, aItem, static_cast<int32_t>(aAmount)};
}

bool SameTargets(const ScriptView& aPrevious, std::span<const ActorSource> aSources)
{
    size_t actors{};
    for (const auto& source : aSources)
        if (source.form && source.handle)
        {
            const auto it = aPrevious.targets.find(source.form);
            if (it == aPrevious.targets.end() || it->second != source.body)
                return false;
            ++actors;
        }
    return actors == aPrevious.targets.size();
}
} // namespace

std::optional<ScriptPublication> PublishScripts(const ScriptView& aOld, const CopyView& aView,
                                                std::span<const ActorSource> aSources,
                                                std::span<const ScriptProfile> aProfiles, uint64_t aVersion,
                                                int64_t aGold, bool aPort)
{
    if (aView.here != aView.host)
    {
        if (aOld.party.empty() || aOld.party.front().body != aView.local)
            return ScriptPublication{{aView.world, aView.here, aView.host, {{aView.here, aView.local}}}};
        return {};
    }

    // The native copy owns its skills and perks. Only rebuild the routing view for a changed
    // roster, bag, personal counter or live target.
    const auto same = [&](const ScriptProfile& profile, const ScriptMember& member) {
        return profile.player == member.player && profile.body == member.body && profile.alive == member.alive &&
               profile.travelling == member.travelling && profile.counters == member.counters &&
               Binding(aView, profile) == member.copy && (!member.copy || !aPort || member.handle);
    };
    if (aOld.balances && aOld.balances->version == aVersion && std::ranges::equal(aProfiles, aOld.party, same) &&
        SameTargets(aOld, aSources))
        return {};

    ScriptPublication result{{aView.world, aView.here, aView.host}};
    auto& next = result.view;
    next.balances = aOld.balances;
    if (!next.balances || next.balances->version != aVersion)
    {
        auto amounts = std::make_shared<ScriptBalances>();
        amounts->version = aVersion;
        amounts->gold = aGold;
        for (const auto& player : aProfiles)
        {
            auto& bag = amounts->bags[player.player];
            for (const auto& [key, count] : player.bag)
                if (count > 0)
                {
                    bag[key.base] += count;
                    if (!key.RequiresActorState())
                        amounts->spendable[key.base] += count;
                }
        }
        next.balances = std::move(amounts);
    }
    next.party.reserve(aProfiles.size());
    for (const auto& profile : aProfiles)
    {
        ScriptMember member{profile.player, profile.body, Binding(aView, profile)};
        member.alive = profile.alive;
        member.travelling = profile.travelling;
        member.counters = profile.counters;
        if (member.copy)
        {
            if (const auto* previous = aOld.Member(member.player); previous && previous->copy == member.copy)
                member.handle = previous->handle;
        }
        next.party.push_back(std::move(member));
    }
    // Source zero is the local character. NPCs are resolved by their live form on this game only.
    for (const auto& source : aSources)
        if (source.form && source.handle)
            next.targets.emplace(source.form, source.body);
    if (!aPort || !aOld.balances || next.balances == aOld.balances)
        return result;

    // The host engine already relays its own player's events. Compare net guest changes only after entry.
    for (const auto& profile : aProfiles)
    {
        const auto* previous = aOld.Member(profile.player);
        if (profile.player == aView.here || !previous || previous->body != profile.body)
            continue;
        const auto& before = aOld.balances->bags.at(profile.player);
        const auto& after = next.balances->bags.at(profile.player);
        const ScriptCause cause{aView.world, {{}, {}, profile.player, profile.body}};
        for (const auto& [item, count] : after)
        {
            const auto delta = count - (before.contains(item) ? before.at(item) : 0);
            if (const auto change = NetChange(cause, item, delta))
                result.events.push_back(*change);
        }
        for (const auto& [item, count] : before)
            if (!after.contains(item))
                if (const auto change = NetChange(cause, item, -count))
                    result.events.push_back(*change);
    }
    return result;
}
} // namespace Coop
