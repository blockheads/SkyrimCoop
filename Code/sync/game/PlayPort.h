#pragma once
#include <join/PlayTypes.h>
#include <memory>
#include <string_view>

namespace Coop
{
class Game;
struct GameInput;
class PartyArchive;
struct SaveAccess;
enum class SaveMode : uint8_t;
struct ProgressPort;

// The storage pump posts file and load results to the current Game. Progress reports use the same game.
struct PlayPort
{
    virtual ~PlayPort() = default;
    [[nodiscard]] virtual PlayFrame Pump(Game* apGame) = 0;
    [[nodiscard]] virtual PartyArchive& Archive() = 0;
    [[nodiscard]] virtual HostPlayer ReadHost(uint64_t aAccount, const WorldSave* apRecords) = 0;
    virtual void BindInput(std::shared_ptr<GameInput> aInput) = 0;

    virtual void BeginSaves(SaveMode aMode, WorldId aWorld) = 0;
    // Return the same immutable point the native save callback can read.
    [[nodiscard]] virtual std::shared_ptr<const SaveAccess>
    PublishSaves(std::shared_ptr<const std::string> aRecords) = 0;
    virtual void DrainSaves() = 0;

    [[nodiscard]] virtual std::optional<Character> TakeGuest() = 0;
    [[nodiscard]] virtual ProgressPort& ProgressSource() = 0;

    [[nodiscard]] virtual LoadResult RestoreBackup() = 0;
    virtual void ClearFade() = 0;
    virtual void ClearRefusedLoad() = 0;
    virtual void RequestMainMenu() = 0;
    virtual void EndVisit() = 0;
    virtual void Notify(std::string_view aMessage) = 0;
};
} // namespace Coop
