#pragma once
#include <join/SavePort.h>

namespace Coop
{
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
        Dress,
        Inventory,
        Personal,
        Finished,
        Failed
    };

    explicit Installation(Character aSelected) : m_selected(std::move(aSelected))
    {
    }
    [[nodiscard]] Step Current() const
    {
        return m_step;
    }
    [[nodiscard]] std::optional<BagInstall> Apply(SavePort& aPort);
    void InventorySettled();

  private:
    [[nodiscard]] std::optional<BagInstall> Dress(SavePort& aPort);
    Character m_selected;
    Step m_step{Step::Begin};
    std::optional<size_t> m_remaining;
};
} // namespace Coop
