#pragma once
#include <Values/Identity.h>
#include <Wire/Archive.h>

namespace Coop
{
// These are presentation operations. No native function, VM stack or script handle travels.
enum class ScreenOp : uint8_t
{
    Controls,
    Perspective,
    Camera,
    Driven,
    Cart,
    Fade,
    Music,
    Image,
    Blend,
    Shake,
    Rumble,
    Blood,
    Film,
    Notice,
    Help,
    ResetHelp,
    Idle,
    Animation
};

inline constexpr uint32_t kScreenText = 8192, kScreenButtons = 32, kButtonText = 512;
// A guest can originate a formatted HUD line, never a command or a question for another VM.
struct ScreenNotice
{
    std::string text;
    template <class T> void Fields(T& a) noexcept
    {
        a(Wire::Blob(text, kScreenText));
    }
    bool operator==(const ScreenNotice&) const = default;
};

struct ScreenEffect
{
    ScreenOp op{};
    bool release{};
    uint32_t flags{}, form{};
    ActorLife target{};
    float strength{}, second{}, duration{};
    std::string text;
    template <class T> void Fields(T& a) noexcept
    {
        a(op, release, flags, form, target, strength, second, duration, Wire::Blob(text, kScreenText));
    }
    bool operator==(const ScreenEffect&) const = default;
};

// id orders the stream. Repeated takes and releases by one activity share holder.
struct ScreenChange
{
    ActionId id{}, holder{};
    ScreenEffect effect;
    bool operator==(const ScreenChange&) const = default;
    template <class T> void Fields(T& a) noexcept
    {
        a(id, holder, effect);
    }
};

struct ScreenButton
{
    std::string label;
    template <class T> void Fields(T& a) noexcept
    {
        a(Wire::Blob(label, kButtonText));
    }
    bool operator==(const ScreenButton&) const = default;
};

struct ScriptBox
{
    std::string text;
    std::vector<ScreenButton> buttons;
    template <class T> void Fields(T& a) noexcept
    {
        a(Wire::Blob(text, kScreenText), Wire::List(buttons, kScreenButtons));
    }
    bool operator==(const ScriptBox&) const = default;
};

struct ScreenQuestion
{
    ActionId id{};
    PlayerId chooser{};
    ScriptBox box;
    template <class T> void Fields(T& a) noexcept
    {
        a(id, chooser, box);
    }
    bool operator==(const ScreenQuestion&) const = default;
};

inline constexpr uint32_t kNoButton = UINT32_MAX;
struct ScreenAnswer
{
    ActionId id{};
    uint32_t button{kNoButton};
    template <class T> void Fields(T& a) noexcept
    {
        a(id, button);
    }
    bool operator==(const ScreenAnswer&) const = default;
};
} // namespace Coop
