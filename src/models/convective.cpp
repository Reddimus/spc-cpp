/// @file convective.cpp
/// @brief Day 4-8 and conditional-intensity parsers. Each reads both the
/// GeoJSON and the Esri response shape.

#include "spc/models/convective.hpp"

#include "models/from_tree.hpp"
#include "models/json.hpp"

#include <utility>

namespace spc {

using detail::Json;

std::uint8_t cig_severity_from_label(std::string_view label) noexcept {
	if (label == "CIG1") {
		return 1;
	}
	if (label == "CIG2") {
		return 2;
	}
	if (label == "CIG3") {
		return 3;
	}
	return 0;
}

void detail::append_page(Day48OutlookPayload& payload, const Json& root, ProjectionBudget* budget) {
	const auto read_band = [day = payload.day](const Json& fields, Day48Feature& area) {
		area.day = day;
		area.label = first_string(fields, {"LABEL", "label"});
		area.probability = normalized_probability(fields);
		return area.probability > 0.0;
	};
	append_outlook_areas(payload.features, root, budget, read_band);
}

Day48OutlookPayload parse_day4_8(std::string_view body, std::int32_t day) {
	return detail::from_tree(detail::parse_root_or_throw(body), Day48OutlookPayload{day, {}});
}

void detail::append_page(ConditionalIntensityPayload& payload, const Json& root,
						 ProjectionBudget* budget) {
	const auto read_band = [](const Json& fields, ConditionalIntensityFeature& area) {
		area.label = first_string(fields, {"LABEL", "label"});
		area.cig_level = cig_severity_from_label(area.label);
		return !area.label.empty();
	};
	append_outlook_areas(payload.features, root, budget, read_band);
}

ConditionalIntensityPayload parse_conditional_intensity(std::string_view body, std::int32_t day,
														std::string hazard) {
	return detail::from_tree(detail::parse_root_or_throw(body),
							 ConditionalIntensityPayload{day, std::move(hazard), {}});
}

} // namespace spc
