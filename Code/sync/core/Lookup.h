#pragma once

namespace Coop
{
template <class Map> [[nodiscard]] auto* Find(Map& aMap, const typename Map::key_type& aKey)
{
    const auto it = aMap.find(aKey);
    return it == aMap.end() ? nullptr : &it->second;
}
} // namespace Coop
