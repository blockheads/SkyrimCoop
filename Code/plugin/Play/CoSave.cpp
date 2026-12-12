#include <algorithm>
#include <atomic>
#include <cstddef>
#include <join/rules/CoSaveFiles.h>
#include <plugin/Play/CoSave.h>
#include <utility>

namespace Coop::CoSave
{
namespace
{
constexpr uint32_t kSerialization = 3;
static_assert(offsetof(Registry, WriteRecord) == 0x30);
static_assert(offsetof(Registry, ReadRecordData) == 0x50);

struct Registration
{
    const Registry* registry;
    uint32_t handle;
    Callbacks callbacks;
};
std::atomic<std::shared_ptr<const Registration>> s_active;

std::shared_ptr<const Registration> Current(const Registry* apRegistry)
{
    const auto active = s_active.load();
    return active && active->registry == apRegistry ? active : nullptr;
}

void OnSave(Registry* apRegistry)
{
    const auto active = Current(apRegistry);
    if (!active)
        return;
    const auto bytes = active->callbacks.saving();
    if (!bytes || active != s_active.load())
        return;
    const bool written = !bytes->empty() && bytes->size() <= kMaxCoSaveRecordSize &&
                         apRegistry->WriteRecord(kWorldRecordType, kWorldRecordVersion, bytes->data(),
                                                 static_cast<uint32_t>(bytes->size()));
    if (active->callbacks.written && active == s_active.load())
        active->callbacks.written(written);
}

bool ReadBytes(const Registry& aRegistry, uint32_t aLength, std::string& aBytes)
{
    // A bad length must not allocate the whole record before the first read.
    while (aLength)
    {
        const auto count = std::min(aLength, 64u * 1024u);
        const auto start = aBytes.size();
        aBytes.resize(start + count);
        if (aRegistry.ReadRecordData(&aBytes[start], count) != count)
            return false;
        aLength -= count;
    }
    return true;
}

void OnLoad(Registry* apRegistry)
{
    const auto active = Current(apRegistry);
    if (!active)
        return;
    LoadStatus status = LoadStatus::Missing;
    std::string bytes;
    uint32_t type{}, version{}, length{};
    // GetNextRecordInfo skips unread data, including the old CHAR, FOLL and SYSQ records.
    while (apRegistry->GetNextRecordInfo(&type, &version, &length))
    {
        if (length > kMaxCoSaveRecordSize)
            status = LoadStatus::Invalid;
        else if (type == kWorldRecordType)
        {
            const bool valid = status == LoadStatus::Missing && version == kWorldRecordVersion && length &&
                               ReadBytes(*apRegistry, length, bytes);
            status = valid ? LoadStatus::Present : LoadStatus::Invalid;
        }
    }
    if (active == s_active.load())
        active->callbacks.loaded(status, status == LoadStatus::Present ? std::move(bytes) : std::string{});
}

void OnRevert(Registry* apRegistry)
{
    if (const auto active = Current(apRegistry))
        active->callbacks.revert();
}
} // namespace

bool Attach(QueryInterface aQuery, uint32_t aPluginHandle, bool aFirstLoad, Callbacks aCallbacks)
{
    if (s_active.load() || !aQuery || !aPluginHandle || aPluginHandle == UINT32_MAX || !aCallbacks.saving ||
        !aCallbacks.loaded || !aCallbacks.revert)
        return false;
    const auto* registry = static_cast<const Registry*>(aQuery(kSerialization));
    if (!registry || registry->version != 4 || !registry->SetUniqueID || !registry->SetSaveCallback ||
        !registry->SetLoadCallback || !registry->SetRevertCallback || !registry->WriteRecord ||
        !registry->GetNextRecordInfo || !registry->ReadRecordData)
        return false;

    // SKSE retains the UID per handle and asserts if SetUniqueID runs twice.
    s_active.store(std::make_shared<const Registration>(registry, aPluginHandle, aCallbacks));
    if (aFirstLoad)
        registry->SetUniqueID(aPluginHandle, kCoSavePluginId);
    registry->SetSaveCallback(aPluginHandle, OnSave);
    registry->SetLoadCallback(aPluginHandle, OnLoad);
    registry->SetRevertCallback(aPluginHandle, OnRevert);
    return true;
}

void Detach()
{
    const auto active = s_active.exchange(nullptr);
    if (!active)
        return;
    active->registry->SetSaveCallback(active->handle, nullptr);
    active->registry->SetLoadCallback(active->handle, nullptr);
    active->registry->SetRevertCallback(active->handle, nullptr);
}
} // namespace Coop::CoSave
