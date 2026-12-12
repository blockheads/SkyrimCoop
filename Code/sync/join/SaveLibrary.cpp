#include <algorithm>
#include <join/SaveLibrary.h>
#include <join/rules/CoSaveFiles.h>

namespace Coop
{
SharedImage ShareWorld(const NativeSave& aFiles)
{
    if (aFiles.game.empty())
        return {};
    auto container = WithoutParty(aFiles.coSave);
    return container ? SaveTransfer::MakeImage({aFiles.game, std::move(*container)}) : nullptr;
}

PreparedWorld PrepareWorld(const NativeSave& aFiles, const SharedImage& aBase)
{
    const auto image = ShareWorld(aFiles);
    if (!image)
        return {};
    if (aBase && image->Id == aBase->Id)
        return {aBase, {}};
    const std::string_view prefix = aBase ? std::string_view{aBase->Data} : std::string_view{};
    auto bytes = SaveTransfer::Encode(image->Data, prefix, SaveTransfer::Purpose::Background);
    if (bytes.empty() || bytes.size() > SaveTransfer::kMaxSave)
        return {};
    return {image, {image->Id, aBase ? aBase->Id : std::string{}, static_cast<uint32_t>(image->Data.size()),
                    std::move(bytes)}};
}

void SaveLibrary::Keep(SharedImage aImage)
{
    if (!aImage || aImage->Data.empty() || aImage->Data.size() > SaveTransfer::kMaxSave)
        return;
    Forget(aImage->Id);
    m_bytes += aImage->Data.size();
    m_recent.push_front(std::move(aImage));
    while (m_recent.size() > SaveHeldRequest::kMaxSaves || m_bytes > SaveTransfer::kMaxSave)
    {
        m_bytes -= m_recent.back()->Data.size();
        m_recent.pop_back();
    }
}

void SaveLibrary::Forget(std::string_view aId)
{
    const auto found = std::ranges::find(m_recent, aId, &SaveTransfer::Image::Id);
    if (found == m_recent.end())
        return;
    m_bytes -= (*found)->Data.size();
    m_recent.erase(found);
}

std::vector<std::string> SaveLibrary::Held() const
{
    std::vector<std::string> result;
    result.reserve(m_recent.size());
    for (const auto& image : m_recent)
        result.push_back(image->Id);
    return result;
}

SharedImage SaveLibrary::Base(std::string_view aWanted, std::span<const std::string> aHeld) const
{
    SharedImage other;
    for (const auto& image : m_recent)
    {
        if (std::ranges::find(aHeld, image->Id) == aHeld.end())
            continue;
        if (image->Id == aWanted)
            return image;
        if (!other)
            other = image;
    }
    return other;
}

SharedImage SaveLibrary::Lookup(std::string_view aId) const
{
    const auto found = std::ranges::find(m_recent, aId, &SaveTransfer::Image::Id);
    return found == m_recent.end() ? nullptr : *found;
}

SharedImage SaveLibrary::Verified(std::string_view aId)
{
    auto image = Lookup(aId);
    if (!image || SaveTransfer::Digest(image->Data) == aId)
        return image;
    Forget(aId);
    return {};
}
} // namespace Coop
