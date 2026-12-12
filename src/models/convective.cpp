/// @file convective.cpp
/// @brief Day 4-8 and conditional-intensity parsers. Each reads both the
/// GeoJSON and the Esri response shape.

#include "spc/models/convective.hpp"

#include "models/from_tree.hpp"
#include "models/json.hpp"

#include <chrono>
#include <optional>
#include <stdexcept>
#include <string>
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

Day48OutlookPayload detail::current_day4_8(const Json& root, std::int32_t day,
										   std::chrono::sys_seconds now) {
	using namespace std::chrono;
	const Json* features = lookup(root, "features");
	if (json_string(root, "type") != "FeatureCollection" || !features || !features->is_array() ||
		features->get_array().empty() || lookup(root, "error") || truncated_page(root)) {
		throw std::runtime_error("Missing or incomplete Day 4-8 outlook");
	}
	Day48OutlookPayload result{day, {}};
	std::optional<sys_seconds> cycle;
	for (const Json& feature : features->get_array()) {
		const Json* fields = lookup(feature, "properties");
		const Json* geometry = lookup(feature, "geometry");
		if (!fields || !geometry || json_string(feature, "type") != "Feature") {
			throw std::runtime_error("Incomplete Day 4-8 feature");
		}
		const std::string issue = json_string(*fields, "ISSUE");
		const std::string valid = json_string(*fields, "VALID");
		const std::string expire = json_string(*fields, "EXPIRE");
		const std::optional<sys_seconds> issued = spc_time(issue);
		if (!issued || *issued > now || now - *issued >= days{1} || (cycle && cycle != issued)) {
			throw std::runtime_error("Missing, stale or inconsistent Day 4-8 issue time");
		}
		cycle = issued;
		const sys_seconds start = floor<days>(*issued) + days{day - 1} + 12h;
		if (spc_time(valid) != start || spc_time(expire) != start + days{1}) {
			throw std::runtime_error("Invalid Day 4-8 validity period");
		}
		const std::optional<double> dn = try_json_number_or_numeric_string(*fields, "DN");
		const double probability = normalized_probability(*fields);
		if (!dn || *dn < 0 || *dn > 100 || *dn / 100 != probability) {
			throw std::runtime_error("Missing or inconsistent Day 4-8 probability");
		}
		if (*dn == 0) {
			const Json* parts = lookup(*geometry, "geometries");
			if (features->get_array().size() != 1 ||
				json_string(*geometry, "type") != "GeometryCollection" || !parts ||
				!parts->is_array() || !parts->get_array().empty()) {
				throw std::runtime_error("Invalid quiet Day 4-8 outlook");
			}
			return result;
		}
		Day48Feature area{day,
						  first_string(*fields, {"LABEL", "label"}),
						  probability,
						  parse_rings(*geometry),
						  spc_ts_to_iso8601(issue),
						  spc_ts_to_iso8601(valid),
						  spc_ts_to_iso8601(expire)};
		const Json* coordinates = lookup(*geometry, "coordinates");
		if (!coordinates || !coordinates->is_array() || area.rings.empty() ||
			(json_string(*geometry, "type") == "MultiPolygon" &&
			 area.rings.size() != coordinates->get_array().size())) {
			throw std::runtime_error("Invalid Day 4-8 probability area");
		}
		result.features.push_back(std::move(area));
	}
	return result;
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
