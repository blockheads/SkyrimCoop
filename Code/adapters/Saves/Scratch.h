#pragma once
#include <NoCopyMove.h>
#include <join/SaveTypes.h>
#include <adapters/Saves/PrivateFiles.h>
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
    Scratch();
    ~Scratch();
    NO_COPY_MOVE(Scratch);

    // Recover private captures and loads before Continue. Ignore unmarked files and other running games.
    static void RecoverLoads();
    [[nodiscard]] static bool PrepareHostIdentity();
    [[nodiscard]] static std::optional<SaveIdentity> CurrentIdentity();
    [[nodiscard]] static bool RestoreIdentity(SaveIdentity aIdentity);
    [[nodiscard]] bool CanSave() const;
    [[nodiscard]] std::optional<NativeSave> Take();
    // True means submitted. Call Clear after completion or refusal, and ClearFade on refusal.
    [[nodiscard]] bool Load(std::string_view aGame, std::string_view aCoSave);
    // Valid during Take and from load submission until Clear. Copy it for a deferred observation.
    [[nodiscard]] std::string_view BaseName() const;
    // Call between frames after the native call returns. Retry on false, even after a failed Take or Load.
    [[nodiscard]] bool Clear();
    static void ClearFade();

  private:
    [[nodiscard]] BGSSaveLoadManager* ReadyToSave() const;
    PrivateFiles m_files;
    bool m_submitting{}; // Skyrim can call back while it still borrows the name.
};
} // namespace Coop::Native
