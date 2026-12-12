#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

namespace spc::detail {

struct Category {
	double dn;
	std::string_view label;
	std::uint8_t legacy_severity;
	std::string_view description;
};

inline constexpr std::array<Category, 6> kCategories{{
	{2, "TSTM", 1, "General thunderstorms"},
	{3, "MRGL", 1, "Marginal risk"},
	{4, "SLGT", 2, "Slight risk"},
	{5, "ENH", 3, "Enhanced risk"},
	{6, "MDT", 4, "Moderate risk"},
	{8, "HIGH", 5, "High risk"},
}};
using CategoryIterator = decltype(kCategories)::const_iterator;

constexpr CategoryIterator find_label(std::string_view label) noexcept {
	return std::ranges::find(kCategories, label, &Category::label);
}

} // namespace spc::detail
