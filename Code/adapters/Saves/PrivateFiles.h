#pragma once
#include <NoCopyMove.h>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace Coop::Native
{
enum class PrivateUse : uint8_t
{
    Capture,
    Load
};

// One private transfer in the game's own save directory. No calls into Skyrim.
class PrivateFiles final
{
  public:
    PrivateFiles();
    ~PrivateFiles();
    NO_COPY_MOVE(PrivateFiles);

    [[nodiscard]] static bool Recover(const std::filesystem::path& aDirectory);
    [[nodiscard]] bool Reserve(const std::filesystem::path& aDirectory, uint64_t aToken, PrivateUse aUse);
    [[nodiscard]] bool Active() const { return m_slot != nullptr; }
    [[nodiscard]] const char* Name() const;

    [[nodiscard]] bool ReadCapture(std::string& aGame, std::string& aCoSave);
    [[nodiscard]] bool StageLoad(std::string_view aGame, std::string_view aCoSave);
    [[nodiscard]] bool Clear();

  private:
    struct Slot;
    std::unique_ptr<Slot> m_slot;
};
} // namespace Coop::Native
