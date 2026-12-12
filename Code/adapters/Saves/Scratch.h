#pragma once
#include <NoCopyMove.h>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

struct BGSSaveLoadManager;

namespace Coop::Native
{
// One transfer at a time, on the main thread between frames. Keep it alive through the load callbacks.
class Scratch final
{
  public:
    struct Files
    {
        std::string game;
        std::string coSave;
    };

    // CanSaveGame (35734) includes UI::IsSavingAllowed (82077).
    using SaveCheck = bool (*)(BGSSaveLoadManager*);
    explicit Scratch(SaveCheck aCanSaveGame);
    ~Scratch();
    NO_COPY_MOVE(Scratch);

    [[nodiscard]] bool CanSave() const;
    [[nodiscard]] std::optional<Files> Take();
    // True means submitted. Call Clear after completion or refusal, and ClearFade on refusal.
    [[nodiscard]] bool Load(std::string_view aGame, std::string_view aCoSave);
    // Valid during Take and from load submission until Clear. Copy it for a deferred observation.
    [[nodiscard]] std::string_view BaseName() const;
    // Call between frames after the native call returns. Retry on false, even after a failed Take or Load.
    [[nodiscard]] bool Clear();
    static void ClearFade();

  private:
    struct Slot;
    [[nodiscard]] BGSSaveLoadManager* ReadyToSave() const;
    SaveCheck m_canSaveGame;
    std::unique_ptr<Slot> m_slot;
};
} // namespace Coop::Native
