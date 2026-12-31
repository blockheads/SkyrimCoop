#pragma once

#include <Ui/UiSnapshot.h>
#include <mutex>
#include <span>
#include <string>
#include <vector>

// Input dispatch may overlap drawing. Keep the draft here and hand only pointer
// and navigation events to the render thread for hit testing and highlighting.
class UiInput
{
  public:
    struct Action
    {
        enum class Kind : uint8_t
        {
            MouseDown,
            MouseUp,
            Move,
            Pick,
            Enter,
            Back
        };
        Kind kind{};
        int value{};
    };

    struct Frame
    {
        bool open{};
        std::string draft;
        std::vector<Action> actions;
    };

    using Translate = std::string (*)(uint32_t, bool) noexcept;

    // When taken, forward only releases so held controls can still come up.
    [[nodiscard]] bool Take(std::span<const Ui::Button> aButtons, const Ui::Snapshot& acLatest,
                            std::vector<Ui::Intent>& aIntents, Translate aTranslate) noexcept;
    [[nodiscard]] Frame Read(const Ui::Snapshot& acShown, bool aChatLoaded, bool aJoinLoaded) noexcept;

    void Reset() noexcept;

  private:
    [[nodiscard]] bool TakePanel(const Ui::Button& acButton) noexcept;
    // Whether what is on screen takes it: a waiting guest's escape, the join panel, the watched player's arrows.
    [[nodiscard]] bool TakeShown(const Ui::Button& acButton, const Ui::Snapshot& acLatest, bool aGameplay,
                                 std::vector<Ui::Intent>& aIntents) noexcept;
    void Type(uint32_t aCode, std::vector<Ui::Intent>& aIntents, Translate aTranslate) noexcept;
    void CloseChat() noexcept;

    std::mutex m_lock;
    uint64_t m_revision{};
    bool m_chatAvailable{}, m_buttons{}, m_picker{}, m_spectating{};
    bool m_leftShift{}, m_rightShift{};
    Frame m_pending;
};
