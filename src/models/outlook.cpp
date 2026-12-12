/// @file outlook.cpp
/// @brief Day 1-3 categorical and probabilistic parsers.
///
/// Parsed output is guarded by tests/golden/.

#include "spc/models/outlook.hpp"

#include "models/from_tree.hpp"
#include "models/json.hpp"

#include <string>
#include <utility>

namespace spc {

using detail::Json;

namespace {

/// NOAA SPC categorical dn band codes (from SPC_wx_outlks MapServer renderer;
/// 7 is unused).
std::string label_from_dn(const Json& props) {
	const double dn = detail::dn_value(props).value_or(0.0);
	if (dn == 2.0) {
		return "TSTM";
	}
	if (dn == 3.0) {
		return "MRGL";
	}
	if (dn == 4.0) {
		return "SLGT";
	}
	if (dn == 5.0) {
		return "ENH";
	}
	if (dn == 6.0) {
		return "MDT";
	}
	if (dn == 8.0) {
		return "HIGH";
	}
	return {};
}

} // namespace

std::string detail::categorical_label(const Json& props) {
	std::string label = first_string(props, {"LABEL", "label"});
	if (label.empty()) {
		label = label_from_dn(props);
		if (label.empty()) {
			label = first_string(props, {"dn", "DN"});
		}
	}
	return label;
}

std::uint8_t severity_from_label(std::string_view label) noexcept {
	if (label == "TSTM") {
		return 1; // General thunderstorm (some feeds include this)
	}
	if (label == "MRGL") {
		return 1;
	}
	if (label == "SLGT") {
		return 2;
	}
	if (label == "ENH") {
		return 3;
	}
	if (label == "MDT") {
		return 4;
	}
	if (label == "HIGH") {
		return 5;
	}
	return 0;
}

CategoricalOutlookPayload detail::categorical_from_tree(const Json& root, std::int32_t day_offset,
														detail::ProjectionBudget* budget) {
	CategoricalOutlookPayload payload;
	payload.day_offset = day_offset;
	const Json* features_node = detail::lookup(root, "features");
	if (features_node == nullptr || !features_node->is_array()) {
		return payload;
	}
	detail::PayloadGeometryParser geometry_parser(root, budget);
	for (const Json& feat : features_node->get_array()) {
		const Json* props = detail::feature_fields(feat);
		const Json* geometry = detail::lookup(feat, "geometry");
		if (props == nullptr || geometry == nullptr) {
			continue;
		}
		OutlookFeature of;
		of.label = categorical_label(*props);
		of.severity = severity_from_label(of.label);
		if (of.severity == 0) {
			continue;
		}
		detail::read_outlook_times(*props, of);
		of.rings = geometry_parser.parse(*geometry);
		if (!of.rings.empty()) {
			payload.features.push_back(std::move(of));
		}
	}
	return payload;
}

CategoricalOutlookPayload parse_categorical(std::string_view body, std::int32_t day_offset) {
	return detail::categorical_from_tree(detail::parse_root_or_throw(body), day_offset);
}

ProbOutlookPayload detail::probabilistic_from_tree(const Json& root, std::int32_t day_offset,
												   std::string_view hazard,
												   detail::ProjectionBudget* budget) {
	ProbOutlookPayload payload;
	payload.day_offset = day_offset;
	payload.hazard = hazard;
	const Json* features_node = detail::lookup(root, "features");
	if (features_node == nullptr || !features_node->is_array()) {
		return payload;
	}
	detail::PayloadGeometryParser geometry_parser(root, budget);
	for (const Json& feat : features_node->get_array()) {
		const Json* props = detail::feature_fields(feat);
		const Json* geometry = detail::lookup(feat, "geometry");
		if (props == nullptr || geometry == nullptr) {
			continue;
		}
		ProbOutlookFeature pf;
		pf.hazard = hazard;
		// Feeds publish either a percentage ("5") or a fraction ("0.05").
		pf.probability = detail::normalized_probability(*props);
		if (pf.probability <= 0.0) {
			continue;
		}
		detail::read_outlook_times(*props, pf);
		pf.rings = geometry_parser.parse(*geometry);
		if (!pf.rings.empty()) {
			payload.features.push_back(std::move(pf));
		}
	}
	return payload;
}

// Taken by value for API compatibility.
ProbOutlookPayload
parse_probabilistic(std::string_view body, std::int32_t day_offset,
					std::string hazard) { // NOLINT(performance-unnecessary-value-param)
	return detail::probabilistic_from_tree(detail::parse_root_or_throw(body), day_offset, hazard);
}

} // namespace spc
