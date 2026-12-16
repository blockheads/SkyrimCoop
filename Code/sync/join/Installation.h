#pragma once
#include <core/PlacementPort.h>
#include <join/SavePort.h>
#include <string_view>

namespace Coop
{
struct CharacterRead
{
    std::optional<CharacterSheet> sheet;
    std::string_view problem;
};

[[nodiscard]] CharacterRead ReadCharacter(CharacterPort& aPort);

struct BagInstall
{
    Bag selected;
    Bag loaded;
};

// One install per native load. Every mutation runs between frames, even if the save completed synchronously.
class Installation
{
  public:
    enum class Step : uint8_t
    {
        Begin,
        Learning,
        Dress,
        Inventory, // Process readbacks while the session still refuses player input.
        Personal,
        Placement,
        Finished,
        Failed
    };

    Installation(Character aSelected, uint64_t aNow) : m_selected(std::move(aSelected)), m_started(aNow)
    {
    }
    [[nodiscard]] Step Current() const
    {
        return m_step;
    }
    [[nodiscard]] std::string_view Problem() const
    {
        return m_problem;
    }
    [[nodiscard]] std::optional<BagInstall> Apply(SavePort& aPort, uint64_t aNow, PlacementPort* apPlacement = nullptr);
    void InventorySettled();

  private:
    [[nodiscard]] std::optional<BagInstall> Dress(SavePort& aPort);
    void Place(PlacementPort* apPlacement, uint64_t aNow);
    void Fail(std::string_view aReason);
    Character m_selected;
    uint64_t m_started;
    std::string m_problem;
    Step m_step{Step::Begin};
    TalentChanges m_issued;
    uint32_t m_learningFrames{};
    std::optional<size_t> m_remaining;
    std::optional<uint64_t> m_placingSince;
    bool m_moving{};
};
} // namespace Coop
