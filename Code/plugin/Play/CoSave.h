#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace Coop::CoSave
{
enum class LoadStatus : uint8_t
{
    Missing,
    Invalid,
    Present
};

struct Callbacks
{
    // A null snapshot omits SKCP. Only Present delivers bytes, owned by the receiver.
    std::shared_ptr<const std::string> (*saving)(){};
    void (*loaded)(LoadStatus, std::string){};
    void (*revert)(){};
    // Optional result for a supplied snapshot. SKSE finishes the file after the callback returns.
    void (*written)(bool){};
};

using QueryInterface = void* (*)(uint32_t);
// GetPluginHandle is legal only during SKSE's first load. A replacement DLL uses the handed-off handle.
[[nodiscard]] bool Attach(QueryInterface aQuery, uint32_t aPluginHandle, bool aFirstLoad, Callbacks aCallbacks);
// Change registrations outside SKSE serialization, before releasing the callback owner.
void Detach();

// SKSE 2.3.1 PluginAPI.h, SKSESerializationInterface v4. Keep the unused slots in ABI order.
struct Registry
{
    using Event = void (*)(Registry*);

    uint32_t version;
    void (*SetUniqueID)(uint32_t, uint32_t);
    void (*SetRevertCallback)(uint32_t, Event);
    void (*SetSaveCallback)(uint32_t, Event);
    void (*SetLoadCallback)(uint32_t, Event);
    void (*SetFormDeleteCallback)(uint32_t, void (*)(uint64_t));
    bool (*WriteRecord)(uint32_t, uint32_t, const void*, uint32_t);
    bool (*OpenRecord)(uint32_t, uint32_t);
    bool (*WriteRecordData)(const void*, uint32_t);
    bool (*GetNextRecordInfo)(uint32_t*, uint32_t*, uint32_t*);
    uint32_t (*ReadRecordData)(void*, uint32_t);
    bool (*ResolveHandle)(uint64_t, uint64_t*);
    bool (*ResolveFormId)(uint32_t, uint32_t*);
};
} // namespace Coop::CoSave
