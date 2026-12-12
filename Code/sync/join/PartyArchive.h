#pragma once
#include <atomic>
#include <join/Images.h>
#include <memory>

namespace Coop
{
class Game;
// Native solo saves keep the last complete party, even after its listener has closed.
// Revert clears the previous world. Only a host publication or an ordinary load may replace it.
class PartyArchive
{
  public:
    using Record = std::shared_ptr<const std::string>;

    // Empty while a change is unsettled. Never substitute the previous solo snapshot.
    [[nodiscard]] Record Publish(Game& aHost);

    void Replace(Record aRecords)
    {
        m_records.store(std::move(aRecords));
    }

    [[nodiscard]] Record Current() const
    {
        return m_records.load();
    }

    [[nodiscard]] std::optional<WorldSave> Open() const
    {
        const auto bytes = Current();
        return bytes ? ReadRecords(*bytes) : std::nullopt;
    }

  private:
    std::atomic<Record> m_records;
};
} // namespace Coop
