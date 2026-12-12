#pragma once
#include <Values/WorldSave.h>
#include <cstdint>
#include <filesystem>
#include <utility>
#include <vector>

namespace Coop
{
// A guest's last complete snapshot of each character, independent of the host's saves.
class LocalCharacters
{
  public:
    // Independent of world saves. Version 7 is the first guest file format on this development branch.
    static constexpr uint32_t kVersion = 7;
    using Skipped = void (*)(const std::filesystem::path&);
    explicit LocalCharacters(std::filesystem::path aDirectory) : m_directory(std::move(aDirectory))
    {
    }
    [[nodiscard]] std::vector<Character> Load(uint64_t aAccount, Skipped aSkipped = nullptr) const;
    [[nodiscard]] bool Store(const Character& aCharacter) const;

  private:
    std::filesystem::path m_directory;
};
} // namespace Coop
