#pragma once
#include <Interface/FxDelegateArgs.h>
#include <Primitives.h>
#include <WorkerView.h>
#include <maps/MapPort.h>
#include <utility>
#include <vector>

struct MapMenu;
struct TESForm;

namespace Coop::Native
{
class Map final : public MapPort
{
  public:
    [[nodiscard]] static std::optional<MarkerEvent> Change(const TESForm* apForm, uint32_t aFlags,
                                                          const void* apCaller);
    [[nodiscard]] std::optional<MapPoint> Pin() const override;
    [[nodiscard]] std::optional<Discovery> ReadMarker(uint32_t aReference) const override;
    [[nodiscard]] bool SetPin(const std::optional<MapPoint>& aPin) override;
    [[nodiscard]] bool SetMarker(Discovery aPlace) override;
    [[nodiscard]] std::optional<uint32_t> Space(SubjectId aCell) const override;

    void Show(const PartyMarkers& aMarkers) override;
    void Clear() override;
    void Attach();
    void Draw(MapMenu& aMenu);
    void BeforeCompass();
    void AfterCompass(bool aDrew);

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
        std::optional<NiPoint3> point{};
        std::optional<std::pair<double, double>> screen{};
    };
    std::string m_layer;
    std::vector<Clip> m_clips;
    uint64_t m_drawn{};
    std::vector<GFxValue> m_values;
    WorkerView<Overlay>::Snapshot m_upload;
    uint32_t m_start{}, m_previousStart{}, m_previousCount{};
};
} // namespace Coop::Native
