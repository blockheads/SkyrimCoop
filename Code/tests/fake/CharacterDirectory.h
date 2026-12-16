#pragma once
#include <catch2/catch.hpp>
#include <chrono>
#include <filesystem>
#include <plugin/Play/LocalCharacters.h>

namespace Coop::Tests
{
struct CharacterDirectory
{
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() /
        ("coop-records-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const std::filesystem::path directory = root / "characters";
    const LocalCharacters files{directory};

    CharacterDirectory()
    {
        REQUIRE(std::filesystem::create_directory(root));
    }
    ~CharacterDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }
    CharacterDirectory(const CharacterDirectory&) = delete;
    CharacterDirectory& operator=(const CharacterDirectory&) = delete;
    CharacterDirectory(CharacterDirectory&&) = delete;
    CharacterDirectory& operator=(CharacterDirectory&&) = delete;
};
} // namespace Coop::Tests
