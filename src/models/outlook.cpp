/// @file outlook.cpp
/// @brief Day 1-3 categorical and probabilistic parsers.
///
/// Parsed output is guarded by tests/golden/.

#include "spc/models/outlook.hpp"

#include "models/from_tree.hpp"
#include "models/json.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace spc {

using detail::Json;

detail::CategoryIterator detail::categorical_band(const Json& props) {
	std::string label = first_string(props, {"LABEL", "label"});
	if (label.empty()) {
		const double dn = dn_value(props).value_or(0.0);
		const CategoryIterator band = std::ranges::find(kCategories, dn, &Category::dn);
		if (band != kCategories.end()) {
			return band;
		}
		label = first_string(props, {"dn", "DN"});
	}
	return find_label(label);
}

std::uint8_t severity_from_label(std::string_view label) noexcept {
	const detail::CategoryIterator band = detail::find_label(label);
	return band == detail::kCategories.end() ? 0 : band->legacy_severity;
}

void detail::append_page(CategoricalOutlookPayload& payload, const Json& root,
						 ProjectionBudget* budget) {
	const auto read_band = [](const Json& fields, OutlookFeature& area) {
		const CategoryIterator band = categorical_band(fields);
		if (band == kCategories.end()) {
			return false;
		}
		area.label = band->label;
		area.severity = band->legacy_severity;
		return true;
	};
	append_outlook_areas(payload.features, root, budget, read_band);
}

CategoricalOutlookPayload parse_categorical(std::string_view body, std::int32_t day_offset) {
	return detail::from_tree(detail::parse_root_or_throw(body),
							 CategoricalOutlookPayload{day_offset, {}});
}

void detail::append_page(ProbOutlookPayload& payload, const Json& root, ProjectionBudget* budget) {
	const auto read_band = [&payload](const Json& fields, ProbOutlookFeature& area) {
		area.probability = normalized_probability(fields);
		area.hazard = payload.hazard;
		return area.probability > 0.0;
	};
	append_outlook_areas(payload.features, root, budget, read_band);
}

ProbOutlookPayload parse_probabilistic(std::string_view body, std::int32_t day_offset,
									   std::string hazard) {
	return detail::from_tree(detail::parse_root_or_throw(body),
							 ProbOutlookPayload{day_offset, std::move(hazard), {}});
}

} // namespace spc
