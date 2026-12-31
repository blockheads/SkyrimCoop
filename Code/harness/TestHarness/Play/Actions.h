#pragma once

#include <TestHarness/Play/ActionSteer.h>
#include <TestHarness/Play/PlayerInput.h>

#include <nlohmann/json.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace TestHarness::Controls
{
// One checked action at a time on the game thread. Keep conditions are checked on the very frame
// that can end the action, before reporting success.
class Actions
{
public:
    // {"cmd": "act", ...}: starts one (a running one is cancelled). The spec's errors refuse it.
    [[nodiscard]] nlohmann::json Start(const nlohmann::json& acSpec);
    // Its phase, and once ended its outcome.
    [[nodiscard]] nlohmann::json State() const;
    void Cancel();
    [[nodiscard]] bool HoldsButton(Button aButton) const;
    // Once a frame, in the world.
    void Poll();

private:
    struct Point
    {
        uint32_t Ref = 0; // 0x14 the player
        std::optional<Position> At;
    };
    struct Condition
    {
        std::string Kind;
        Point A, B;
        float Value = 0.f;
        uint32_t Id = 0;
        bool Flag = true;
    };
    struct Watch
    {
        std::string Name, Kind;
        Point A, B;
        ActionSteer::Extremes Seen;
        std::optional<float> Last;
    };
    enum class Phase
    {
        Idle,
        Ready,
        Running,
        Ended
    };

    [[nodiscard]] bool Parse(const nlohmann::json& acSpec, std::string& aError);
    [[nodiscard]] bool ParseWatch(const nlohmann::json& acValue, std::string& aError);
    [[nodiscard]] bool ParseTurn(const nlohmann::json& acTurn, std::string& aError);
    [[nodiscard]] bool ParseButton(const nlohmann::json& acValue, std::string& aError);
    [[nodiscard]] static bool ParsePoint(const nlohmann::json& acValue, Point& aPoint);
    [[nodiscard]] static bool ParseCondition(const nlohmann::json& acValue, Condition& aCondition, std::string& aError);
    [[nodiscard]] static std::optional<Position> PlaceOf(const Point& acPoint);
    // Whether it holds now, and what was read (for a failure's reason).
    [[nodiscard]] bool Holds(const Condition& acCondition, std::string& aRead) const;
    [[nodiscard]] std::optional<float> Measure(const Watch& acWatch) const;
    [[nodiscard]] std::optional<std::array<float, 2>> AimGoal() const;
    void End(const std::string& acStatus, const std::string& acReason);
    [[nodiscard]] nlohmann::json Watched() const;

    Phase m_phase = Phase::Idle;
    uint32_t m_id = 0;
    std::string m_name;
    std::vector<Condition> m_ready, m_until, m_keep;
    std::vector<Watch> m_watches;
    std::vector<Button> m_buttons;
    size_t m_pressed{};
    // Turning: to fixed angles, or toward a reference each frame (its yaw, and its pitch unless fixed).
    std::optional<float> m_yaw, m_pitch;
    Point m_face;
    bool m_hasFace = false;
    float m_rate = 60.f; // degrees a second at most (a sudden turn drops a held object)
    float m_aimTolerance = 0.5f;
    ActionSteer::Axis m_yawAxis, m_pitchAxis;
    bool m_allowMenus = false;
    bool m_series = false;
    double m_readySeconds = 5.0, m_seconds = 20.0, m_keepAfter = 0.0;
    // Its clocks: real time since it started, game time (frames it ran, not paused) since it ran.
    std::chrono::steady_clock::time_point m_started, m_lastPoll;
    double m_runSeconds = 0.0;
    uint64_t m_frames = 0;
    std::vector<std::pair<uint32_t, Position>> m_starts; // moved_less's references at the start
    nlohmann::json m_outcome;
    nlohmann::json m_seriesRows = nlohmann::json::array();
};
} // namespace TestHarness::Controls
