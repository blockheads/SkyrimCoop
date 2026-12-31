#include <Clocks.h>
#include <TestHarness/Play/Actions.h>
#include <Values/Identity.h>
#include <algorithm>
#include <cmath>
#include <format>
#include <glm/glm.hpp>
#include <spdlog/spdlog.h>

namespace TestHarness::Controls
{
namespace
{
constexpr size_t cSeriesLimit = 4000;

double Since(std::chrono::steady_clock::time_point aStart) noexcept
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - aStart).count();
}

float DistanceXy(const Position& a, const Position& b) noexcept
{
    return std::hypot(a[0] - b[0], a[1] - b[1]);
}

float Distance(const Position& a, const Position& b) noexcept
{
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

std::string Round(const std::optional<Position>& acAt)
{
    return acAt ? std::format("({:.0f}, {:.0f}, {:.0f})", (*acAt)[0], (*acAt)[1], (*acAt)[2]) : "nowhere";
}
} // namespace

bool Actions::ParsePoint(const nlohmann::json& acValue, Point& aPoint)
{
    if (acValue.is_string() && acValue.get<std::string>() == "player")
        aPoint.Ref = Coop::kPlayerRef;
    else if (acValue.is_number_unsigned() || acValue.is_number_integer())
        aPoint.Ref = acValue.get<uint32_t>();
    else if (acValue.is_array() && acValue.size() == 3)
        aPoint.At = std::array{acValue[0].get<float>(), acValue[1].get<float>(), acValue[2].get<float>()};
    else
        return false;
    return true;
}

bool Actions::ParseCondition(const nlohmann::json& acValue, Condition& aCondition, std::string& aError)
{
    if (acValue.is_string())
    {
        aCondition.Kind = acValue.get<std::string>();
        if (aCondition.Kind == "on_ground" || aCondition.Kind == "takes_input" || aCondition.Kind == "aimed")
            return true;
        aError = "unknown condition " + aCondition.Kind;
        return false;
    }
    if (!acValue.is_object() || acValue.size() != 1)
    {
        aError = "a condition is a name or {name: arguments}: " + acValue.dump();
        return false;
    }
    const auto& cKind = acValue.begin().key();
    const auto& cArgs = acValue.begin().value();
    aCondition.Kind = cKind;
    if (cKind == "on_ground" || cKind == "takes_input")
        aCondition.Flag = cArgs.get<bool>();
    else if (cKind == "holding")
        aCondition.Id = cArgs.get<uint32_t>(); // 0: holds nothing
    else if (cKind == "aimed" || cKind == "for")
        aCondition.Value = cArgs.get<float>();
    else if (cKind == "near" || cKind == "near_xy" || cKind == "far" || cKind == "far_xy")
    {
        if (!cArgs.is_array() || cArgs.size() != 3 || !ParsePoint(cArgs[0], aCondition.A) || !ParsePoint(cArgs[1], aCondition.B))
        {
            aError = cKind + " takes [a, b, distance]";
            return false;
        }
        aCondition.Value = cArgs[2].get<float>();
    }
    else if (cKind == "moved_less")
    {
        if (!cArgs.is_array() || cArgs.size() != 2 || !ParsePoint(cArgs[0], aCondition.A) || !aCondition.A.Ref)
        {
            aError = "moved_less takes [reference, distance]";
            return false;
        }
        aCondition.Value = cArgs[1].get<float>();
    }
    else
    {
        aError = "unknown condition " + cKind;
        return false;
    }
    return true;
}

bool Actions::ParseWatch(const nlohmann::json& acValue, std::string& aError)
{
    Watch watch;
    watch.Name = acValue.value("name", std::string());
    for (const char* cpKind : {"distance", "distance_xy", "z", "z_between"})
        if (acValue.contains(cpKind))
            watch.Kind = cpKind;
    if (watch.Kind.empty() || acValue.size() != 2)
    {
        aError = "a watch needs a name and one measurement";
        return false;
    }
    const auto& cArgs = acValue[watch.Kind];
    const bool cPlaces = watch.Kind == "z" ? ParsePoint(cArgs, watch.A)
                                           : cArgs.is_array() && cArgs.size() == 2 && ParsePoint(cArgs[0], watch.A) &&
                                                 ParsePoint(cArgs[1], watch.B);
    if (watch.Name.empty() || std::ranges::find(m_watches, watch.Name, &Watch::Name) != m_watches.end() || !cPlaces)
    {
        aError = "a watch is {name, distance|distance_xy|z_between: [a, b]} or {name, z: a}: " + acValue.dump();
        return false;
    }
    m_watches.push_back(watch);
    return true;
}

bool Actions::ParseTurn(const nlohmann::json& acTurn, std::string& aError)
{
    if (acTurn.contains("yaw"))
        m_yaw = acTurn["yaw"].get<float>();
    if (acTurn.contains("pitch"))
        m_pitch = acTurn["pitch"].get<float>();
    m_hasFace = acTurn.contains("face");
    if (m_hasFace && !ParsePoint(acTurn["face"], m_face))
    {
        aError = "turn.face is a reference or a point";
        return false;
    }
    m_rate = acTurn.value("rate", m_rate);
    m_aimTolerance = acTurn.value("tolerance", m_aimTolerance);
    if ((!m_yaw && !m_pitch && !m_hasFace) || m_rate <= 0.f || m_aimTolerance <= 0.f ||
        !std::isfinite(m_yaw.value_or(0.f)) || !std::isfinite(m_pitch.value_or(0.f)) || !std::isfinite(m_rate) ||
        !std::isfinite(m_aimTolerance))
    {
        aError = "turn needs a goal, positive rate and positive tolerance";
        return false;
    }
    return true;
}

bool Actions::ParseButton(const nlohmann::json& acValue, std::string& aError)
{
    const auto cButton = ButtonByName(acValue.get<std::string>());
    if (!cButton)
        aError = "unknown button " + acValue.dump();
    else if (std::ranges::find(m_buttons, *cButton) != m_buttons.end())
        aError = "repeated button " + acValue.dump();
    else
        m_buttons.push_back(*cButton);
    return aError.empty();
}

bool Actions::Parse(const nlohmann::json& acSpec, std::string& aError)
{
    for (const auto* key : {"ready", "until", "keep", "buttons", "watch"})
        if (acSpec.contains(key) && !acSpec[key].is_array())
        {
            aError = std::string(key) + " must be a list";
            return false;
        }
    m_name = acSpec.value("name", std::string("act"));
    const auto cEach = [&](const char* acpKey, auto&& aParse) {
        return std::ranges::all_of(acSpec.value(acpKey, nlohmann::json::array()), aParse);
    };
    const auto cConditions = [&](const char* acpKey, std::vector<Condition>& aInto) {
        return cEach(acpKey, [&](const auto& acValue) {
            return ParseCondition(acValue, aInto.emplace_back(), aError);
        });
    };
    if (!cConditions("ready", m_ready) || !cConditions("until", m_until) || !cConditions("keep", m_keep) ||
        !cEach("watch", [&](const auto& acValue) { return ParseWatch(acValue, aError); }) ||
        !cEach("buttons", [&](const auto& acValue) { return ParseButton(acValue, aError); }) ||
        (acSpec.contains("turn") && !ParseTurn(acSpec["turn"], aError)))
        return false;
    m_allowMenus = acSpec.value("allow_menus", false);
    m_series = acSpec.value("series", false);
    m_keepAfter = acSpec.value("keep_after", 0.0);
    m_readySeconds = acSpec.value("ready_seconds", m_readySeconds);
    m_seconds = acSpec.value("seconds", m_seconds);
    if (m_seconds < 0 || m_readySeconds < 0)
    {
        aError = "action times must be nonnegative";
        return false;
    }
    return true;
}

std::optional<Position> Actions::PlaceOf(const Point& acPoint)
{
    if (acPoint.At)
        return acPoint.At;
    return ReferencePlace(acPoint.Ref);
}

std::optional<std::array<float, 2>> Actions::AimGoal() const
{
    std::optional<float> yaw = m_yaw, pitch = m_pitch;
    if (m_hasFace)
    {
        const auto cMe = ReferencePlace(Coop::kPlayerRef);
        const auto cTarget = PlaceOf(m_face);
        if (!cMe || !cTarget)
            return std::nullopt;
        // From the eyes to an actor's chest or to an object itself.
        const bool cActor = ActorTarget(m_face.Ref);
        const float cDx = (*cTarget)[0] - (*cMe)[0], cDy = (*cTarget)[1] - (*cMe)[1];
        const float cDz = ((*cMe)[2] + 115.f) - ((*cTarget)[2] + (cActor ? 85.f : 0.f));
        const auto aim = ActionSteer::AimRadians(cDx, cDy, cDz);
        yaw = glm::degrees(aim.yaw);
        if (!pitch)
            pitch = glm::degrees(aim.pitch);
    }
    const auto cAt = PlayerAngles();
    if (!cAt)
        return std::nullopt;
    return std::array{yaw.value_or((*cAt)[0]), pitch.value_or((*cAt)[1])};
}

bool Actions::Holds(const Condition& acCondition, std::string& aRead) const
{
    const std::string& cKind = acCondition.Kind;
    if (cKind == "on_ground")
    {
        const int32_t cState = CharacterState();
        aRead = std::format("character state {}", cState);
        return cState >= 0 && (cState == 0) == acCondition.Flag;
    }
    if (cKind == "takes_input")
    {
        const bool cTakes = TakesInput();
        aRead = cTakes ? "takes input" : "a menu, fade or kill cam has the input";
        return cTakes == acCondition.Flag;
    }
    if (cKind == "holding")
    {
        const uint32_t cHeld = Grabbed();
        aRead = cHeld ? std::format("holds {:X}", cHeld) : "holds nothing";
        return cHeld == acCondition.Id;
    }
    if (cKind == "aimed")
    {
        const auto cGoal = AimGoal();
        const auto cAt = PlayerAngles();
        if (!cGoal || !cAt)
        {
            aRead = "no aim";
            return false;
        }
        const float cTolerance = acCondition.Value > 0.f ? acCondition.Value : m_aimTolerance;
        const float cYaw = ActionSteer::AngleError((*cGoal)[0], (*cAt)[0]), cPitch = ActionSteer::AngleError((*cGoal)[1], (*cAt)[1]);
        aRead = std::format("{:.1f} degrees off in yaw, {:.1f} in pitch", cYaw, cPitch);
        return std::fabs(cYaw) <= cTolerance && std::fabs(cPitch) <= cTolerance;
    }
    if (cKind == "for")
    {
        aRead = std::format("{:.2f} s of {:.2f}", m_runSeconds, static_cast<double>(acCondition.Value));
        return m_runSeconds >= static_cast<double>(acCondition.Value);
    }
    if (cKind == "moved_less")
    {
        const auto cNow = PlaceOf(acCondition.A);
        const auto it = std::ranges::find(m_starts, acCondition.A.Ref, &std::pair<uint32_t, Position>::first);
        if (!cNow || it == m_starts.end())
        {
            aRead = std::format("{:X} is gone", acCondition.A.Ref);
            return false;
        }
        const float cMoved = Distance(*cNow, it->second);
        aRead = std::format("{:X} moved {:.1f}", acCondition.A.Ref, cMoved);
        return cMoved < acCondition.Value;
    }
    // near, near_xy, far, far_xy
    const auto cA = PlaceOf(acCondition.A), cB = PlaceOf(acCondition.B);
    if (!cA || !cB)
    {
        aRead = std::format("{} or {} is gone", Round(cA), Round(cB));
        return false;
    }
    const bool cXy = cKind.ends_with("_xy");
    const float cApart = cXy ? DistanceXy(*cA, *cB) : Distance(*cA, *cB);
    aRead = std::format("{:.1f} apart{} ({} and {})", cApart, cXy ? " across" : "", Round(cA), Round(cB));
    return cKind.starts_with("near") ? cApart <= acCondition.Value : cApart >= acCondition.Value;
}

std::optional<float> Actions::Measure(const Watch& acWatch) const
{
    const auto cA = PlaceOf(acWatch.A);
    if (!cA)
        return std::nullopt;
    if (acWatch.Kind == "z")
        return (*cA)[2];
    const auto cB = PlaceOf(acWatch.B);
    if (!cB)
        return std::nullopt;
    if (acWatch.Kind == "z_between")
        return (*cA)[2] - (*cB)[2];
    return acWatch.Kind == "distance_xy" ? DistanceXy(*cA, *cB) : Distance(*cA, *cB);
}

nlohmann::json Actions::Start(const nlohmann::json& acSpec)
{
    Actions next;
    std::string error;
    if (!next.Parse(acSpec, error))
        return {{"ok", false}, {"error", error}};
    next.m_id = m_id + 1;
    Cancel();
    *this = std::move(next);
    m_phase = Phase::Ready;
    m_started = m_lastPoll = std::chrono::steady_clock::now();
    spdlog::info("Action {} '{}': waiting until ready", m_id, m_name);
    return {{"ok", true}, {"id", m_id}};
}

bool Actions::HoldsButton(Button aButton) const
{
    return m_phase == Phase::Running && std::ranges::find(m_buttons, aButton) != m_buttons.end();
}

nlohmann::json Actions::Watched() const
{
    nlohmann::json watched = nlohmann::json::object();
    for (const auto& cWatch : m_watches)
        watched[cWatch.Name] = {{"min", cWatch.Seen.Min ? nlohmann::json(*cWatch.Seen.Min) : nlohmann::json()},
                                {"max", cWatch.Seen.Max ? nlohmann::json(*cWatch.Seen.Max) : nlohmann::json()},
                                {"min_frame", cWatch.Seen.MinFrame}, {"max_frame", cWatch.Seen.MaxFrame},
                                {"last", cWatch.Last ? nlohmann::json(*cWatch.Last) : nlohmann::json()}};
    return watched;
}

void Actions::End(const std::string& acStatus, const std::string& acReason)
{
    bool released = true;
    while (m_pressed)
        if (!Set(m_buttons[--m_pressed], false))
            released = false;
    m_phase = Phase::Ended;
    m_outcome = {{"status", released ? acStatus : "failed"}, {"reason", released ? acReason : "button release unavailable"}, {"frame", m_frames}, {"seconds", m_runSeconds},
                 {"real_seconds", Since(m_started)}, {"watched", Watched()}};
    if (m_series)
        m_outcome["series"] = std::move(m_seriesRows);
    spdlog::info("Action {} '{}': {} after {} frames ({:.2f} s){}{}", m_id, m_name, acStatus, m_frames, m_runSeconds,
                 acReason.empty() ? "" : ": ", acReason);
}

void Actions::Cancel()
{
    if (m_phase == Phase::Ready || m_phase == Phase::Running)
        End("cancelled", "");
}

nlohmann::json Actions::State() const
{
    static constexpr const char* cPhases[] = {"idle", "ready", "running", "ended"};
    nlohmann::json state = {{"ok", true}, {"id", m_id}, {"phase", cPhases[static_cast<int>(m_phase)]}, {"frame", m_frames},
                            {"seconds", m_runSeconds}};
    if (m_phase == Phase::Ended)
        state["outcome"] = m_outcome;
    else if (m_phase == Phase::Running)
        state["watched"] = Watched();
    return state;
}

void Actions::Poll()
{
    if (m_phase != Phase::Ready && m_phase != Phase::Running)
        return;
    const auto cNow = std::chrono::steady_clock::now();
    const double cDelta = std::chrono::duration<double>(cNow - m_lastPoll).count();
    m_lastPoll = cNow;
    std::string read;

    if (m_phase == Phase::Ready)
    {
        for (const auto& cCondition : m_ready)
            if (!Holds(cCondition, read))
            {
                if (Since(m_started) > m_readySeconds)
                    End("not_ready", std::format("{} never held: {}", cCondition.Kind, read));
                return;
            }
        m_phase = Phase::Running;
        for (const auto* list : {&m_keep, &m_until})
            for (const auto& cCondition : *list)
                if (cCondition.Kind == "moved_less")
                    if (const auto cAt = PlaceOf(cCondition.A))
                        m_starts.emplace_back(cCondition.A.Ref, *cAt);
        for (const auto button : m_buttons)
        {
            if (Down(button) || !Set(button, true))
            {
                End("failed", "button already held or input unavailable");
                return;
            }
            ++m_pressed;
        }
        spdlog::info("Action {} '{}': ready after {:.2f} s, running", m_id, m_name, Since(m_started));
        return;
    }

    // A paused frame adds no time to the running action.
    if (!m_allowMenus && !TakesInput())
        return;
    ++m_frames;
    m_runSeconds += cDelta;

    for (auto& watch : m_watches)
    {
        watch.Last = Measure(watch);
        if (watch.Last)
            watch.Seen.Add(*watch.Last, m_frames);
    }
    if (m_series && m_seriesRows.size() < cSeriesLimit)
    {
        nlohmann::json row = {Coop::WallMs()};
        for (const auto& cWatch : m_watches)
            row.push_back(cWatch.Last ? nlohmann::json(*cWatch.Last) : nlohmann::json());
        m_seriesRows.push_back(std::move(row));
    }

    for (const auto& cCondition : m_keep)
        if (m_runSeconds >= m_keepAfter && !Holds(cCondition, read))
        {
            End("failed", std::format("frame {} ({:.2f} s): {} broke: {}", m_frames, m_runSeconds, cCondition.Kind, read));
            return;
        }
    if (!m_until.empty() && std::ranges::all_of(m_until, [&](const Condition& acCondition) { std::string unused; return Holds(acCondition, unused); }))
    {
        End("done", "");
        return;
    }
    if (m_runSeconds > m_seconds)
    {
        std::string why;
        for (const auto& cCondition : m_until)
            if (!Holds(cCondition, read))
            {
                why = std::format("{} not reached: {}", cCondition.Kind, read);
                break;
            }
        End(m_until.empty() ? "done" : "timeout", why);
        return;
    }

    // Steer: mouse counts toward the aim, at most m_rate degrees a second.
    if (m_yaw || m_pitch || m_hasFace)
        if (const auto cGoal = AimGoal())
            if (const auto cAt = PlayerAngles())
            {
                const float cMax = std::max(0.05f, m_rate * static_cast<float>(cDelta));
                const int32_t cDx = m_yawAxis.Step((*cGoal)[0], (*cAt)[0], cMax, m_aimTolerance * 0.5f);
                const int32_t cDy = m_pitchAxis.Step((*cGoal)[1], (*cAt)[1], cMax, m_aimTolerance * 0.5f);
                if ((cDx || cDy) && !MoveMouse(cDx, cDy))
                    End("failed", "mouse input unavailable");
            }
}
} // namespace TestHarness::Controls
