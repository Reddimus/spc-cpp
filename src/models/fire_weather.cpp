/// @file fire_weather.cpp
/// @brief Fire-weather parser, with its own label and severity mapping.

#include "spc/models/fire_weather.hpp"

#include "models/from_tree.hpp"
#include "models/json.hpp"

#include <string>

namespace spc {

using detail::Json;

namespace {

/// Days 1 and 2 publish only a dn band index, and the two layers use the same
/// indexes for different labels.
std::string label_from_dn(const Json& props, FireWeatherLayer layer) {
	const double dn = detail::dn_value(props).value_or(0.0);
	if (layer == FireWeatherLayer::Outlook) {
		if (dn == 5.0) {
			return "ELEV";
		}
		if (dn == 8.0) {
			return "CRIT";
		}
		if (dn == 10.0) {
			return "EXTM";
		}
	}
	if (layer == FireWeatherLayer::DryThunderstorm) {
		if (dn == 5.0) {
			return "IDRT";
		}
		if (dn == 8.0) {
			return "SDRT";
		}
	}
	return {};
}

} // namespace

std::uint8_t fire_severity_from_label(std::string_view label) noexcept {
	if (label == "ELEV") {
		return 1;
	}
	if (label == "CRIT") {
		return 2;
	}
	if (label == "EXTM") {
		return 3;
	}
	return 0;
}

void detail::append_page(FireWeatherPayload& payload, const Json& root, ProjectionBudget* budget,
						 FireWeatherLayer layer) {
	const auto read_band = [day = payload.day, layer](const Json& fields,
													  FireWeatherFeature& area) {
		area.label = first_string(fields, {"LABEL", "label"});
		if (dn_value(fields) == 0.0 || area.label == "Probability Too Low") {
			return false;
		}
		area.day = day;
		area.layer = layer;
		if (day >= 3) {
			area.probability = normalized_probability(fields);
			if (area.probability <= 0.0) {
				return false;
			}
		} else if (area.label.empty()) {
			area.label = label_from_dn(fields, layer);
			if (area.label.empty()) {
				return false;
			}
		}
		area.severity = fire_severity_from_label(area.label);
		return true;
	};
	append_outlook_areas(payload.features, root, budget, read_band);
}

FireWeatherPayload parse_fire_weather(std::string_view body, std::int32_t day,
									  FireWeatherLayer layer) {
	FireWeatherPayload payload{day, {}};
	detail::append_page(payload, detail::parse_root_or_throw(body), nullptr, layer);
	return payload;
}

} // namespace spc
