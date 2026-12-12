#pragma once
#include <Values/StackKey.h>
#include <cmath>
#include <optional>

namespace Coop
{
enum class Reason : uint8_t
{
    Gone,
    Held,
    Ineligible,
    StaleOffer,
    Insufficient,
    TransferFailed,
    Overflow,
    DifferentStack
};
enum class Side : uint8_t
{
    Buy,
    Sell
};

struct Grip
{
    PlayerId writer{};
    ActionId action{};
    template <class T> void Fields(T& a) noexcept
    {
        a(writer, action);
    }
    bool operator==(const Grip&) const = default;
};

struct BodyRotation
{
    float x{}, y{}, z{}, w{1};
    template <class T> void Fields(T& a) noexcept
    {
        a(x, y, z, w);
    }
    bool operator==(const BodyRotation&) const = default;
};

struct Pose
{
    SubjectId object{};
    ActionId action{};
    uint64_t tick{};
    float x{};
    float y{};
    float z{};
    BodyRotation rotation;
    template <class T> void Fields(T& a) noexcept
    {
        a(object, action, tick, x, y, z, rotation);
    }
    bool operator==(const Pose&) const = default;
    [[nodiscard]] bool WellFormed() const
    {
        const auto& q = rotation;
        const float length2 = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) && std::abs(length2 - 1) < 0.001f;
    }
};

struct LooseItem
{
    SubjectId object{};
    StackKey item;
    bool present{};
    std::optional<Grip> grip;
    Pose pose{};
    int32_t count{1};
    template <class T> void Fields(T& a) noexcept
    {
        a(object, item, present, grip, pose, count);
    }
    bool operator==(const LooseItem&) const = default;
};

struct Quantity
{
    StackKey item;
    int32_t count{};
    template <class T> void Fields(T& a) noexcept
    {
        a(item, count);
    }
    bool operator==(const Quantity&) const = default;
};

struct Take
{
    SubjectId object{};
    ActorLife actor{};
    Quantity seen;
    template <class T> void Fields(T& a) noexcept
    {
        a(object, actor, seen);
    }
    bool operator==(const Take&) const = default;
};

struct Grab
{
    SubjectId object{};
    ActorLife actor{};
    uint64_t press{};
    template <class T> void Fields(T& a) noexcept
    {
        a(object, actor, press);
    }
    bool operator==(const Grab&) const = default;
};

struct Release
{
    ActorLife actor{};
    Pose rest{};
    template <class T> void Fields(T& a) noexcept
    {
        a(actor, rest);
    }
    bool operator==(const Release&) const = default;
};

struct Taken
{
    SubjectId object{};
    std::optional<Grip> released;
    PlayerId winner{};
    Quantity stack;
    template <class T> void Fields(T& a) noexcept
    {
        a(object, released, winner, stack);
    }
    bool operator==(const Taken&) const = default;
};

struct RollCorrection
{
    ActorLife actor;
    ItemId previous{};
    Quantity expected;
    template <class T> void Fields(T& a) noexcept
    {
        a(actor, previous, expected);
    }
    bool operator==(const RollCorrection&) const = default;
};

struct Unavailable
{
    SubjectId object{};
    Reason reason{};
    uint64_t press{};
    std::optional<RollCorrection> roll;
    template <class T> void Fields(T& a) noexcept
    {
        a(object, reason, press, roll);
    }
    bool operator==(const Unavailable&) const = default;
};

struct Amount
{
    StackKey item;
    int32_t delta{};
    template <class T> void Fields(T& a) noexcept
    {
        a(item, delta);
    }
    bool operator==(const Amount&) const = default;
};

struct Report
{
    ActorLife actor{};
    uint64_t change{};
    Amount amount{};
    std::optional<ActorLife> trainer;
    template <class T> void Fields(T& a) noexcept
    {
        a(actor, change, amount, trainer);
    }
    bool operator==(const Report&) const = default;
};

struct AliasStack
{
    SubjectId stack{};
    SubjectId source{};
    ItemId item{};
    bool inParty{};
    template <class T> void Fields(T& a) noexcept
    {
        a(stack, source, item, inParty);
    }
    bool operator==(const AliasStack&) const = default;
};

struct AliasTake
{
    ActorLife actor{};
    SubjectId source{};
    SubjectId stack{};
    template <class T> void Fields(T& a) noexcept
    {
        a(actor, source, stack);
    }
    bool operator==(const AliasTake&) const = default;
};

struct AliasMoved
{
    ActionId action{};
    SubjectId stack{};
    PlayerId finder{};
    template <class T> void Fields(T& a) noexcept
    {
        a(action, stack, finder);
    }
    bool operator==(const AliasMoved&) const = default;
};

struct Stock
{
    SubjectId merchant{};
    ItemId item{};
    uint64_t revision{};
    int32_t count{};
    int32_t buy{};
    int32_t sell{};
    template <class T> void Fields(T& a) noexcept
    {
        a(merchant, item, revision, count, buy, sell);
    }
    bool operator==(const Stock&) const = default;
};

struct Trade
{
    ActorLife actor{};
    SubjectId merchant{};
    ItemId item{};
    uint64_t revision{};
    int32_t price{};
    Side side{};
    template <class T> void Fields(T& a) noexcept
    {
        a(actor, merchant, item, revision, price, side);
    }
    bool operator==(const Trade&) const = default;
};
} // namespace Coop
