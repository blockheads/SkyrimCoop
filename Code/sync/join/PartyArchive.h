#pragma once
#include <atomic>
#include <join/Images.h>
#include <join/rules/CoSaveFiles.h>
#include <memory>
#include <utility>

namespace Coop
{
class Game;
// Publish a version and its bytes together. Only ordinary saves can copy an opaque record.
class PartyArchive
{
  public:
    using Record = std::shared_ptr<const std::string>;

    // Empty while a change is unsettled. Never substitute the previous solo snapshot.
    [[nodiscard]] Record Publish(Game& aHost, bool aLeaving = false);
    [[nodiscard]] bool KeepTimers(const SaveAccess& aLast);

    // The serial publisher transfers these with the bytes returned by Publish, before the next frame.
    [[nodiscard]] GuestSamples TakeSamples()
    {
        return std::exchange(m_samples, {});
    }

    void Replace(Record aRecords)
    {
        Remember({std::move(aRecords)});
    }

    void Load(WorldRecord aRecord)
    {
        if (aRecord.Status() == LoadStatus::Present && !ReadRecords(*aRecord.bytes))
            aRecord.damaged = true;
        Remember(std::move(aRecord));
    }

    [[nodiscard]] WorldRecord Solo() const
    {
        const auto record = m_record.load();
        return record ? *record : WorldRecord{};
    }

    [[nodiscard]] Record Current() const
    {
        const auto record = Solo();
        return record.Status() == LoadStatus::Present ? record.bytes : nullptr;
    }

    [[nodiscard]] std::optional<WorldSave> Open() const
    {
        const auto bytes = Current();
        return bytes ? ReadRecords(*bytes) : std::nullopt;
    }

  private:
    void Remember(WorldRecord aRecord)
    {
        m_record.store(std::make_shared<const WorldRecord>(std::move(aRecord)));
    }

    GuestSamples m_samples;
    std::atomic<std::shared_ptr<const WorldRecord>> m_record;
};
} // namespace Coop
