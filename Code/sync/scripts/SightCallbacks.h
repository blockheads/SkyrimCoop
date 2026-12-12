#pragma once
#include <atomic>
#include <map>
#include <mutex>
#include <party/ActivityTypes.h>
#include <scripts/SpatialTypes.h>

namespace Coop
{
struct SightRequest
{
    PlayerId player{};
    SightCheck check;
};
struct SightResult
{
    uint32_t stack{};
    bool sees{};
};
struct SightWork
{
    std::vector<SightRequest> requests;
    std::vector<SightResult> results;
};

// Owned by one host world. The leaf lock covers only values. Never resolve a form, call the VM,
// send a message or acquire another lock while holding it.
class SightCallbacks
{
  public:
    [[nodiscard]] std::optional<bool> Read(const ScriptView& aView, SightQuestion aQuestion, bool aLocal);
    [[nodiscard]] bool Wait(uintptr_t aStack, uint32_t aId, SightQuestion aQuestion);
    void End(uintptr_t aStack);
    [[nodiscard]] bool Waiting() const;
    void Report(PlayerId aSender, const ActorFacts& aPlayer, const SightReport& aReply);
    [[nodiscard]] SightWork Refresh(const ScriptView& aView, uint64_t aNow);
    [[nodiscard]] std::vector<SightResult> Close();

  private:
    struct Camera
    {
        PlayerId player{};
        SightCheck check;
        std::optional<bool> answer;
        uint64_t sent{}, used{};
        bool confirmed{}, expired{};
    };
    struct Stack
    {
        uintptr_t address{};
        uint32_t id{};
        SightQuestion question;
        uint64_t since{};
    };
    [[nodiscard]] std::optional<bool> Observe(const ScriptView& aView, SightQuestion aQuestion, bool aLocal);
    // Leaf inside Skyrim's condition walk. No engine, transport or other locks under it.
    mutable std::mutex m_lock;
    std::atomic<bool> m_waiting;
    std::map<SightKey, Camera> m_cameras;
    std::vector<Stack> m_stacks;
    uint64_t m_now{}, m_next{};
    bool m_closed{};
};
} // namespace Coop
