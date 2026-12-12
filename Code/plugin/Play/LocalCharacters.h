#pragma once
#include <Values/WorldSave.h>
#include <cstddef>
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
    using Skipped = void (*)(const std::filesystem::path&);
    explicit LocalCharacters(std::filesystem::path aDirectory) : m_directory(std::move(aDirectory))
    {
    }
    [[nodiscard]] std::vector<Character> Load(uint64_t aAccount, Skipped aSkipped = nullptr) const;
    // Report encoded size even if the disk write fails. Zero means encoding did not complete.
    [[nodiscard]] bool Store(const Character& aCharacter, size_t* apEncodedBytes = nullptr) const;
    [[nodiscard]] bool Matches(const Character& aCharacter) const;

  private:
    std::filesystem::path m_directory;
};
} // namespace Coop
