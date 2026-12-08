#pragma once

#include <algorithm>
#include <cstddef>
#include <span>
#include <vector>

// Up to aCount elements of acValues from aFirst (one message's share of a long list); none past the end.
template <class T> std::span<const T> Slice(const std::vector<T>& acValues, size_t aFirst, size_t aCount) noexcept
{
    const size_t cFirst = std::min(aFirst, acValues.size());
    return std::span(acValues).subspan(cFirst, std::min(aCount, acValues.size() - cFirst));
}
