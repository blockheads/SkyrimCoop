#pragma once
#include <join/AdmissionTypes.h>
#include <join/CharacterMenuTypes.h>

namespace Coop
{
enum class GuestDeparture : uint8_t;

// Between frames. The offer is borrowed only until the next operation on the connection.
struct CharacterMenuPort
{
    virtual ~CharacterMenuPort() = default;
    [[nodiscard]] virtual MenuStatus Status() const = 0;
    [[nodiscard]] virtual const std::optional<Catalogue>& Offer() const = 0;
    [[nodiscard]] virtual std::vector<Character> LoadProfiles(uint64_t aAccount) = 0;
    [[nodiscard]] virtual PlayerCapture Capture(uint64_t aAccount, CharacterSourceRow aSource) = 0;
    [[nodiscard]] virtual bool BackUp() = 0;
    virtual void ForgetBackup() = 0;
    [[nodiscard]] virtual bool StartCreation() = 0;
    [[nodiscard]] virtual CreationUpdate PumpCreation() = 0;
    virtual void CancelCreation() = 0;
    virtual void Displaced() = 0;
    [[nodiscard]] virtual bool Choose(const Selection& aSelection) = 0;
    virtual void Selected() = 0;
    virtual void Leave(GuestDeparture aCause) = 0;
};
} // namespace Coop
