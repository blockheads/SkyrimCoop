#pragma once
#include <catch2/catch.hpp>
#include <filesystem>
#include <plugin/Play/LocalCharacters.h>
#include <random>

namespace Coop::Tests
{
struct CharacterDirectory
{
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() /
        ("coop-records-" + std::to_string(std::random_device{}()));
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
