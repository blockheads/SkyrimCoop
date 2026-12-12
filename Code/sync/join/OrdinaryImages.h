#pragma once

#include <algorithm>
#include <join/SaveTransfer.h>
#include <join/rules/Ordinary.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Coop
{
// The library owns the images. Keep only the evidence needed to recognize an ordinary pair on a later load.
class OrdinaryImages
{
  public:
    void Remember(const PairStamp& aFiles, std::string aRecordHash, const SharedImage& aImage)
    {
        std::erase_if(m_known, [&](const Entry& entry) { return entry.image.expired() || entry.files == aFiles; });
        if (!aImage || !CompletePair(aFiles))
            return;
        // Keep replaces by image ID. An equivalent new image can still serve earlier files.
        for (auto& entry : m_known)
            if (const auto held = entry.image.lock(); held && held->Id == aImage->Id)
                entry.image = aImage;
        // Bound the filename evidence even when many saves share one unchanged world.
        if (m_known.size() >= SaveHeldRequest::kMaxSaves)
            m_known.erase(m_known.begin());
        m_known.push_back({aFiles, std::move(aRecordHash), aImage});
    }

    [[nodiscard]] bool Known(const PairStamp& aFiles) const
    {
        const auto* entry = Find(aFiles);
        return entry && !entry->image.expired();
    }

    [[nodiscard]] static bool SameRecords(const std::string& aHash, const std::string* apRecords)
    {
        if (!apRecords)
            return aHash.empty();
        return !apRecords->empty() && SaveTransfer::Digest(*apRecords) == aHash;
    }

    [[nodiscard]] SharedImage Match(const PairStamp& aFiles, const std::string* apRecords) const
    {
        const auto* entry = Find(aFiles);
        if (!entry)
            return {};
        const auto image = entry->image.lock();
        return image && SameRecords(entry->recordHash, apRecords) ? image : nullptr;
    }

  private:
    struct Entry
    {
        PairStamp files;
        std::string recordHash;
        std::weak_ptr<const SaveTransfer::Image> image;
    };

    [[nodiscard]] const Entry* Find(const PairStamp& aFiles) const
    {
        const auto it = std::ranges::find(m_known, aFiles, &Entry::files);
        return it == m_known.end() ? nullptr : &*it;
    }

    std::vector<Entry> m_known;
};
} // namespace Coop
