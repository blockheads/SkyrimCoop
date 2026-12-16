#pragma once
#include <string_view>
#include <time/TimeTypes.h>

namespace Coop
{
inline constexpr uint32_t kPauseFlags = 0x1 | 0x20 | 0x1000000;
[[nodiscard]] uint32_t SessionFlags(std::string_view aName, uint32_t aFlags, bool aPlaying,
                                    bool aSharedRest = false);
[[nodiscard]] bool CloseWindow(const MenuWatch& aWatch, const MenuTarget& aTarget);

enum class RestMessageStep : uint8_t { Native, Suppress, Cancel };
[[nodiscard]] RestMessageStep DecideRestMessage(bool aActive, bool aUpdate, bool aHide, bool aForceHide,
                                              const RestMenu& aMenu);
enum class MapAction : uint8_t { PlayerModel, Freeze, HideModel, RestoreModel };
[[nodiscard]] std::optional<bool> MenuModeOverride(bool aPlaying);
[[nodiscard]] std::optional<bool> DecideMapAction(MapAction aAction, bool aPlaying, bool aModel,
                                                  std::optional<bool> aOpen = {});
[[nodiscard]] bool ClearLocalMap(bool aPlaying, bool aPaused);
[[nodiscard]] bool ConsumeMapUpdate(bool aPlaying, bool aPaused, bool aUpdate, bool aMapMessage);

} // namespace Coop
