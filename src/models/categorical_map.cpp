#include "models/from_tree.hpp"
#include "spc/geometry.hpp"
#include "spc/models/outlook.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <ranges>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace spc {
namespace {

using detail::Json;
using Time = std::optional<std::chrono::sys_seconds>;

bool in_range(LonLat point) {
	return point.lon >= -180 && point.lon <= 180 && point.lat >= -90 && point.lat <= 90;
}

bool covers(const std::vector<detail::MapArea>& areas, LonLat point) {
	return std::ranges::any_of(
		areas, [point](const detail::MapArea& area) { return area.contains(point); });
}

Time timestamp(const Json& fields, const char* upper, const char* lower) {
	if (!detail::lookup(fields, upper) && !detail::lookup(fields, lower)) {
		return std::nullopt;
	}
	const Time value = detail::spc_time(detail::first_string(fields, {upper, lower}));
	if (!value) {
		throw std::runtime_error(std::string{"Invalid categorical timestamp: "} + upper);
	}
	return value;
}

std::vector<Polygon> polygon_rings(const Json& polygon) {
	if (!polygon.is_array() || polygon.get_array().empty()) {
		throw std::runtime_error("Missing outlook polygon rings");
	}
	std::vector<Polygon> rings;
	for (const Json& coordinates : polygon.get_array()) {
		Polygon ring = detail::read_ring(coordinates);
		if (ring.size() < 4 || ring.front().lon != ring.back().lon ||
			ring.front().lat != ring.back().lat || !std::ranges::all_of(ring, in_range) ||
			detail::ring_signed_area(ring) == 0) {
			throw std::runtime_error("Invalid outlook polygon ring");
		}
		rings.push_back(std::move(ring));
	}
	return rings;
}

bool empty_collection(const Json& geometry) {
	const Json* parts = detail::lookup(geometry, "geometries");
	return detail::json_string(geometry, "type") == "GeometryCollection" && parts &&
		   parts->is_array() && parts->get_array().empty();
}

} // namespace

void detail::MapReader::append_areas(std::vector<MapArea>& areas, const Json& geometry) {
	const std::string type = json_string(geometry, "type");
	const Json* coords = lookup(geometry, "coordinates");
	if (!coords || !coords->is_array() || coords->get_array().empty()) {
		throw std::runtime_error("Missing outlook coordinates");
	}
	const auto add = [&areas](const Json& polygon) {
		MapArea area{.rings = polygon_rings(polygon)};
		for (const LonLat point : area.rings.front()) {
			area.lower.lon = std::min(area.lower.lon, point.lon);
			area.lower.lat = std::min(area.lower.lat, point.lat);
			area.upper.lon = std::max(area.upper.lon, point.lon);
			area.upper.lat = std::max(area.upper.lat, point.lat);
		}
		areas.push_back(std::move(area));
	};
	if (type == "Polygon") {
		add(*coords);
	} else if (type == "MultiPolygon") {
		std::ranges::for_each(coords->get_array(), add);
	} else {
		throw std::runtime_error("Expected an outlook Polygon or MultiPolygon");
	}
}

void detail::MapReader::append(CategoricalMap& map, const Json& root) {
	static_assert(std::tuple_size_v<decltype(map.bands_)> == kCategories.size());
	const Json* features = lookup(root, "features");
	if (json_string(root, "type") != "FeatureCollection" || !features || !features->is_array() ||
		lookup(root, "error")) {
		throw std::runtime_error("Expected an SPC GeoJSON FeatureCollection");
	}
	for (const Json& feature : features->get_array()) {
		const Json* fields = lookup(feature, "properties");
		const Json* geometry = lookup(feature, "geometry");
		if (!fields || !geometry || json_string(feature, "type") != "Feature") {
			throw std::runtime_error("Incomplete categorical feature");
		}
		// SPC's static feed marks a day without thunderstorms with one DN 0
		// feature and no geometry. It has to be the whole map, without a risk
		// label contradicting DN 0.
		const CategoryIterator band = categorical_band(*fields);
		const bool quiet = band == kCategories.end() && map.empty() &&
						   features->get_array().size() == 1 && !truncated_page(root) &&
						   dn_value(*fields) == 0.0 && empty_collection(*geometry);
		if (!quiet && band == kCategories.end()) {
			throw std::runtime_error("Unknown categorical label");
		}
		const Time issued = timestamp(*fields, "ISSUE", "issue");
		const Time start = timestamp(*fields, "VALID", "valid");
		const Time end = timestamp(*fields, "EXPIRE", "expire");
		if (start.has_value() != end.has_value() || (start && start >= end)) {
			throw std::runtime_error("Invalid categorical validity period");
		}
		if (map.empty()) {
			map.issued_ = issued;
			map.start_ = start;
			map.end_ = end;
		} else if (map.issued_ != issued || map.start_ != start || map.end_ != end) {
			throw std::runtime_error("Mixed categorical forecasts; fetch the whole map again");
		}
		if (!quiet) {
			const std::size_t index = static_cast<std::size_t>(band - kCategories.begin());
			append_areas(map.bands_[index], *geometry);
		}
	}
}

Result<CategoricalMap> parse_categorical_map(std::string_view body) try {
	const Json root = detail::parse_root_or_throw(body);
	if (detail::truncated_page(root)) {
		return std::unexpected(Error::parse("Incomplete categorical map: more pages required"));
	}
	CategoricalMap map;
	detail::MapReader::append(map, root);
	return map;
} catch (const std::exception&) {
	return std::unexpected(detail::current_failure());
}

bool CategoricalMap::empty() const noexcept {
	return std::ranges::all_of(
		bands_, [](const std::vector<detail::MapArea>& band) { return band.empty(); });
}

bool detail::MapArea::contains(LonLat point) const noexcept {
	if (point.lon < lower.lon || point.lon > upper.lon || point.lat < lower.lat ||
		point.lat > upper.lat) {
		return false;
	}
	const auto inside = [point](const Polygon& ring) {
		return point_in_polygon(point.lon, point.lat, ring);
	};
	return inside(rings.front()) && std::ranges::none_of(rings | std::views::drop(1), inside);
}

Result<std::vector<std::string_view>> CategoricalMap::labels_at(LonLat point) const try {
	if (!in_range(point)) {
		return std::unexpected(
			Error::invalid_request("Expected longitude [-180,180] and latitude [-90,90]"));
	}
	std::vector<std::string_view> labels;
	for (std::size_t index = 0; index < bands_.size(); ++index) {
		if (covers(bands_[index], point)) {
			labels.push_back(detail::kCategories[index].label);
		}
	}
	return labels;
} catch (const std::exception&) {
	return std::unexpected(detail::current_failure());
}

std::optional<double> Day48Map::contour_at(LonLat point) const {
	std::optional<double> highest;
	for (const Band& band : bands_) {
		if ((!highest || band.probability > *highest) && covers(band.areas, point)) {
			highest = band.probability;
		}
	}
	return highest;
}

Result<std::optional<double>> Day48Map::probability_at(LonLat point) const try {
	if (!in_range(point)) {
		return std::unexpected(
			Error::invalid_request("Expected longitude [-180,180] and latitude [-90,90]"));
	}
	return contour_at(point);
} catch (const std::exception&) {
	return std::unexpected(detail::current_failure());
}

Result<Day48Comparison> Day48Map::compare_at(LonLat point, const Day48Map& update) const try {
	if (start_ != update.start_ || issued_ >= update.issued_) {
		return std::unexpected(
			Error::invalid_request("Expected a later issue for the same forecast period"));
	}
	if (!in_range(point)) {
		return std::unexpected(
			Error::invalid_request("Expected longitude [-180,180] and latitude [-90,90]"));
	}
	return Day48Comparison{contour_at(point), update.contour_at(point)};
} catch (const std::exception&) {
	return std::unexpected(detail::current_failure());
}

OutlookValidity CategoricalMap::validity_at(std::chrono::sys_seconds time) const noexcept {
	if (!start_ || !end_) {
		return OutlookValidity::Unknown;
	}
	if (time < *start_) {
		return OutlookValidity::Upcoming;
	}
	return time < *end_ ? OutlookValidity::InEffect : OutlookValidity::Expired;
}

} // namespace spc
