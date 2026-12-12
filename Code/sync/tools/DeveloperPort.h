#pragma once
#include <core/ActorTypes.h>
#include <optional>
#include <string>
#include <tools/DeveloperTypes.h>

namespace Coop
{
class DeveloperPort
{
  public:
    virtual ~DeveloperPort() = default;
    virtual void Console(const std::string& aLine) = 0;
    [[nodiscard]] virtual bool GodMode() const = 0;
    virtual void GodMode(bool aOn) = 0;
    virtual void KillMoveChance(std::optional<uint8_t> aPercent) = 0;
    virtual void KillHostiles() = 0;

    // Null selects the local player. A missing or replaced copy must fail the operation.
    [[nodiscard]] virtual uint32_t ReferenceId(const ActorKey* apCopy) = 0;
    virtual void Horses(const ActorKey* apCopy, const HorseOrder& aOrder) = 0;
};
} // namespace Coop
