#pragma once
#include <Interface/FxDelegateArgs.h>
#include <Primitives.h>
#include <WorkerView.h>
#include <atomic>
#include <maps/MapPort.h>
#include <utility>
#include <vector>

struct IMenu;
struct MapMenu;
struct NiCamera;
class UI;
struct TESForm;

namespace Coop::Native
{
struct CompassSlots
{
    uint32_t start{}, count{};
    bool operator==(const CompassSlots&) const = default;
};

struct MapDisplay
{
    CompassSlots slots;
    uint32_t mapFailures{}, hudFailures{};
};

class Map final : public MapPort
{
  public:
    [[nodiscard]] static std::optional<uint32_t> Change(const TESForm* apForm, uint32_t aFlags);
    [[nodiscard]] std::optional<MapPoint> Pin() const override;
    [[nodiscard]] std::optional<Discovery> ReadMarker(uint32_t aReference) const override;
    [[nodiscard]] bool SetPin(const std::optional<MapPoint>& aPin) override;
    [[nodiscard]] bool SetMarker(Discovery aPlace) override;

    void Show(const PartyMarkers& aMarkers) override;
    void Clear() override;
    void Attach();
    void Opening(UI& aUi, IMenu& aMenu);
    void Draw(MapMenu& aMenu);
    void BeforeCompass();
    void AfterCompass(bool aDrew);
    [[nodiscard]] MapDisplay Display() const
    {
        return {m_slots.load(), m_mapFailures.load(), m_hudFailures.load()};
    }

  private:
    struct Overlay
    {
        PartyMarkers members;
        uint64_t labels{};
    };
    WorkerView<Overlay> m_view;
    uint64_t m_labels{};

    // Owned by the corresponding menu callback. No movie, camera or game reference survives a refresh.
    struct Clip
    {
        std::string visible, x, y;
        uint32_t world{};
        Destination source{};
        bool sameSpace{};
        std::optional<NiPoint3> point;
        std::optional<std::pair<double, double>> screen;
    };
    void CompassFailed(const char* apPart);
    void Erase(GFxMovie& aMovie, const std::string& aLayer);
    // One hidden pin a member. Returns the part map.swf lacks, if any.
    [[nodiscard]] const char* Build(GFxMovie& aMovie, const std::string& aParent, const std::string& aLayer,
                                    const Overlay& aView);
    // As fractions of the map's width and height. None: out of its view.
    [[nodiscard]] static std::optional<std::pair<double, double>> Locate(Clip& aClip, const PartyMarker& aMarker,
                                                                         const MapMenu& aMenu, NiCamera* apCamera);
    std::atomic<unsigned> m_failedLayers;
    std::atomic<bool> m_failedHud;
    std::atomic<uint32_t> m_mapFailures, m_hudFailures;
    std::string m_layer;
    std::vector<Clip> m_clips;
    uint64_t m_drawn{};
    std::vector<GFxValue> m_values;
    CompassSlots m_appended;
    std::atomic<CompassSlots> m_slots;
};
} // namespace Coop::Native
