#pragma once
#include <core/Lookup.h>
#include <maps/MapPort.h>

namespace Coop::Tests
{
struct FakeMap final : MapPort
{
    std::map<uint32_t, Discovery> places;
    std::optional<MapPoint> pin;
    std::map<SubjectId, uint32_t> spaces;
    PartyMarkers shown;
    mutable unsigned reads{}, lookups{};
    unsigned writes{}, refreshes{}, clears{};

    std::optional<MapPoint> Pin() const override
    {
        return pin;
    }
    std::optional<Discovery> ReadMarker(uint32_t aReference) const override
    {
        ++reads;
        if (const auto* marker = Find(places, aReference))
            return *marker;
        return {};
    }
    bool SetPin(const std::optional<MapPoint>& aPin) override
    {
        if (aPin && aPin->world != 0x3c)
            return false;
        if (aPin != pin)
        {
            pin = aPin;
            ++writes;
        }
        return true;
    }
    bool SetMarker(Discovery aPlace) override
    {
        auto* current = Find(places, aPlace.reference);
        if (!current)
            return false;
        if (*current != aPlace)
        {
            *current = aPlace;
            ++writes;
        }
        return true;
    }
    std::optional<uint32_t> Space(SubjectId aCell) const override
    {
        ++lookups;
        if (const auto* space = Find(spaces, aCell))
            return *space;
        return 0;
    }
    void Show(const PartyMarkers& aMarkers) override
    {
        shown = aMarkers;
        ++refreshes;
    }
    void Clear() override
    {
        shown.clear();
        ++clears;
    }
};
} // namespace Coop::Tests
