#pragma once
#include <Interface/GFxArray.h>
#include <Interface/GFxMovie.h>
#include <NoCopyMove.h>
#include <string>

namespace Coop::Native::Movie
{
inline GFxValue Number(double aNumber)
{
    GFxValue value{};
    value.type = GFxValue::kNumber;
    value.value.number = aNumber;
    return value;
}

inline GFxValue Boolean(bool aFlag)
{
    GFxValue value{};
    value.type = GFxValue::kBoolean;
    value.value.boolean = aFlag;
    return value;
}

inline GFxValue String(const char* apString)
{
    GFxValue value{};
    value.type = GFxValue::kString;
    value.value.string = apString;
    return value;
}

struct Value
{
    Value() = default;
    NO_COPY_MOVE(Value);
    ~Value()
    {
        GFxArray::Release(data);
    }
    GFxValue data{};
};

inline std::optional<double> Read(const GFxMovie& aMovie, const std::string& aPath)
{
    Value result;
    if (!aMovie.GetVariable(&result.data, aPath.c_str()))
        return {};
    if ((result.data.type & GFxValue::kTypeMask) == GFxValue::kNumber)
        return result.data.value.number;
    if ((result.data.type & GFxValue::kTypeMask) == GFxValue::kBoolean)
        return result.data.value.boolean ? 1.0 : 0.0;
    return {};
}

inline void Set(GFxMovie& aMovie, const std::string& aPath, GFxValue aValue)
{
    aMovie.SetVariable(aPath.c_str(), aValue, 0);
}
} // namespace Coop::Native::Movie
