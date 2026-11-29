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
	const double dn = detail::json_number_or_numeric_string(props, "dn");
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

CategoricalOutlookPayload detail::categorical_from_tree(const Json& root, std::int32_t day_offset) {
	CategoricalOutlookPayload payload;
	payload.day_offset = day_offset;
	const Json* features_node = detail::lookup(root, "features");
	if (features_node == nullptr || !features_node->is_array()) {
		return payload;
	}
	for (const Json& feat : features_node->get_array()) {
		const Json* props = detail::lookup(feat, "properties");
		const Json* geometry = detail::lookup(feat, "geometry");
		if (props == nullptr || !props->is_object() || geometry == nullptr) {
			continue;
		}
		OutlookFeature of;
		// SPC uses either `LABEL` or `label` or `dn` depending on product.
		of.label = detail::first_string(*props, {"LABEL", "label"});
		if (of.label.empty()) {
			of.label = label_from_dn(*props);
			if (of.label.empty()) {
				of.label = detail::json_string(*props, "dn");
			}
		}
		of.severity = severity_from_label(of.label);
		if (of.severity == 0) {
			continue;
		}
		of.issued_at = detail::first_timestamp(*props, {"ISSUE", "issue"});
		of.valid_from = detail::first_timestamp(*props, {"VALID", "valid"});
		of.valid_until = detail::first_timestamp(*props, {"EXPIRE", "expire"});
		of.rings = detail::parse_rings(*geometry);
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
												   std::string_view hazard) {
	ProbOutlookPayload payload;
	payload.day_offset = day_offset;
	payload.hazard = hazard;
	const Json* features_node = detail::lookup(root, "features");
	if (features_node == nullptr || !features_node->is_array()) {
		return payload;
	}
	for (const Json& feat : features_node->get_array()) {
		const Json* props = detail::lookup(feat, "properties");
		const Json* geometry = detail::lookup(feat, "geometry");
		if (props == nullptr || !props->is_object() || geometry == nullptr) {
			continue;
		}
		ProbOutlookFeature pf;
		pf.hazard = hazard;
		// Feeds publish either a percentage ("5") or a fraction ("0.05").
		pf.probability = detail::normalized_probability(*props);
		if (pf.probability <= 0.0) {
			continue;
		}
		pf.issued_at = detail::first_timestamp(*props, {"ISSUE", "issue"});
		pf.valid_from = detail::first_timestamp(*props, {"VALID", "valid"});
		pf.valid_until = detail::first_timestamp(*props, {"EXPIRE", "expire"});
		pf.rings = detail::parse_rings(*geometry);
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
