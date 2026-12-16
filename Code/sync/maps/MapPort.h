#pragma once
#include <maps/MapTypes.h>

namespace Coop
{
struct MapPort
{
    virtual ~MapPort() = default;
    [[nodiscard]] virtual std::optional<MapPoint> Pin() const = 0;
    [[nodiscard]] virtual std::optional<Discovery> ReadMarker(uint32_t aReference) const = 0;
    [[nodiscard]] virtual bool SetPin(const std::optional<MapPoint>& aPin) = 0;
    [[nodiscard]] virtual bool SetMarker(Discovery aPlace) = 0;

    [[nodiscard]] bool Apply(const MapChange& aChange)
    {
        return aChange.place ? SetMarker(*aChange.place) : SetPin(aChange.pin);
    }

    // A cell's worldspace, zero indoors. No resolution through old worlds' handles.
    [[nodiscard]] virtual std::optional<uint32_t> Space(SubjectId aCell) const = 0;
    virtual void Show(const PartyMarkers& aMarkers) = 0;
    virtual void Clear() = 0;
};
} // namespace Coop
