#pragma once
#include <holders/HolderPort.h>

struct ExtraDataList;
struct TESBoundObject;
struct TESObjectREFR;
enum class ITEM_REMOVE_REASON;

namespace Coop::Native
{
class ActorCopies;
class Containers final : public HolderPort
{
  public:
    explicit Containers(ActorCopies& aActors) : m_actors(aActors)
    {
    }
    void Notify(std::string_view aMessage) override;
    std::optional<HolderRead> Read(const HolderTarget& aTarget) override;
    std::optional<HolderRead> Change(const HolderTarget& aTarget, const HolderEdit& aEdit) override;

  private:
    std::optional<HolderRead> Access(const HolderTarget& aTarget, const HolderEdit* apEdit);
    ActorCopies& m_actors;
};

// On the menu thread. Only values leave the call. A matching but unsupported selection is consumed.
[[nodiscard]] HolderInput OpenHolderMenu(uint32_t aHandle);
struct HolderSelection
{
    bool intercepted{};
    std::optional<HolderInput> input;
};
[[nodiscard]] HolderSelection SelectHolderItem(const TESObjectREFR* apFrom, const TESObjectREFR* apTo,
                                               const TESBoundObject* apBase, ExtraDataList* apList, int32_t aCount,
                                               ITEM_REMOVE_REASON aReason);
} // namespace Coop::Native
