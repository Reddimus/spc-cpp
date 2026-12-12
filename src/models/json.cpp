#include "models/json.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <exception>
#include <format>
#include <glaze/util/fast_float.hpp>
#include <limits>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace spc::detail {

namespace {

struct JsonReadOptions : glz::opts {
	bool validate_trailing_whitespace{true};
};

constexpr double kMercatorRadius = 6378137.0;
constexpr double kDegrees = 180.0 / std::numbers::pi;

void validate_mercator(const Polygon& ring) {
	for (const LonLat point : ring) {
		if (!std::isfinite(point.lon) || !std::isfinite(point.lat) ||
			std::abs(point.lon) > kMercatorRadius * std::numbers::pi ||
			std::abs(point.lat) > kMercatorRadius * std::numbers::pi) {
			throw std::runtime_error("Invalid Esri Web Mercator coordinates");
		}
	}
}

LonLat inverse_mercator(LonLat point) {
	return {(point.lon / kMercatorRadius) * kDegrees,
			std::copysign(90.0 - 2.0 * kDegrees *
									 std::atan(std::exp(-std::abs(point.lat) / kMercatorRadius)),
						  point.lat)};
}

std::size_t mercator_edge_steps(LonLat a, LonLat b) {
	if (a.lon == b.lon || a.lat == b.lat) {
		return 1; // Axis-aligned edges stay straight after projection.
	}
	// Inverse latitude has |second derivative| <= 1/(2 R^2). A 10 km
	// vertical step bounds linear interpolation error to < 1 metre on R.
	return std::max(std::size_t{1},
					static_cast<std::size_t>(std::ceil(std::abs(b.lat - a.lat) / 10000.0)));
}

std::size_t mercator_inserted_points(const Polygon& ring, std::size_t remaining) {
	std::size_t inserted = 0;
	for (std::size_t i = 0; i < ring.size(); ++i) {
		const std::size_t extra = mercator_edge_steps(ring[i], ring[(i + 1) % ring.size()]) - 1;
		if (extra > remaining - inserted) {
			throw std::runtime_error("Esri Web Mercator payload exceeds the added-point limit");
		}
		inserted += extra;
	}
	return inserted;
}

Polygon project_mercator_ring(const Polygon& ring, std::size_t inserted) {
	Polygon projected;
	projected.reserve(ring.size() + inserted);
	for (std::size_t i = 0; i < ring.size(); ++i) {
		const LonLat a = ring[i];
		const LonLat b = ring[(i + 1) % ring.size()];
		projected.push_back(inverse_mercator(a));
		const std::size_t steps = mercator_edge_steps(a, b);
		for (std::size_t j = 1; j < steps; ++j) {
			const double t = static_cast<double>(j) / static_cast<double>(steps);
			projected.push_back(
				inverse_mercator({std::lerp(a.lon, b.lon, t), std::lerp(a.lat, b.lat, t)}));
		}
	}
	return projected;
}

} // namespace

const Json* lookup(const Json& obj, const char* key) {
	if (!obj.is_object()) {
		return nullptr;
	}
	const glz::generic::object_t& o = obj.get_object();
	glz::generic::object_t::const_iterator it = o.find(key);
	if (it == o.end()) {
		return nullptr;
	}
	return &it->second;
}

std::string json_string(const Json& obj, const char* key) {
	const Json* v = lookup(obj, key);
	return v != nullptr && v->is_string() ? v->get<std::string>() : std::string{};
}

ParsedNumber parse_double(std::string_view text) {
	// Glaze's bundled fast_float follows std::from_chars, which libc++ lacks for
	// floating point before version 20 and Apple ships only from macOS 26.
	ParsedNumber parsed;
	const glz::fast_float::from_chars_result result =
		glz::fast_float::from_chars(text.data(), text.data() + text.size(), parsed.value);
	if (result.ec != std::errc{}) {
		return ParsedNumber{};
	}
	parsed.consumed = static_cast<std::size_t>(result.ptr - text.data());
	parsed.ok = true;
	return parsed;
}

std::optional<double> try_json_number_or_numeric_string(const Json& obj, const char* key) {
	const Json* v = lookup(obj, key);
	if (v == nullptr) {
		return std::nullopt;
	}
	if (v->is_number()) {
		const double number = v->get<double>();
		return std::isfinite(number) ? std::optional<double>{number} : std::nullopt;
	}
	if (v->is_string()) {
		// Every value SPC publishes is a whole number string. "5xyz" or "2.5in"
		// is not 5 or 2.5, as fire weather's no-risk check already agrees, and
		// no field means "nan" or "inf"; all of those are unreadable.
		const std::string& text = v->get<std::string>();
		const ParsedNumber parsed = parse_double(text);
		return parsed.ok && parsed.consumed == text.size() && std::isfinite(parsed.value)
				   ? std::optional<double>{parsed.value}
				   : std::nullopt;
	}
	return std::nullopt;
}

double json_number_or_numeric_string(const Json& obj, const char* key) {
	return try_json_number_or_numeric_string(obj, key).value_or(0.0);
}

std::optional<double> dn_value(const Json& obj) {
	const std::optional<double> dn = try_json_number_or_numeric_string(obj, "dn");
	return dn ? dn : try_json_number_or_numeric_string(obj, "DN");
}

double normalized_probability(const Json& obj) {
	std::optional<double> value = try_json_number_or_numeric_string(obj, "LABEL");
	if (!value) {
		value = try_json_number_or_numeric_string(obj, "label");
	}
	if (!value) {
		value = try_json_number_or_numeric_string(obj, "dn");
	}
	if (!value) {
		return 0.0;
	}
	const double normalized = *value > 1.0 ? *value / 100.0 : *value;
	return normalized >= 0.0 && normalized <= 1.0 ? normalized : 0.0;
}

Error current_failure() noexcept {
	try {
		try {
			throw;
		} catch (const std::exception& exception) {
			return Error::parse(exception.what());
		}
	} catch (const std::exception&) {
		return {ErrorCode::ParseError, {}, 0, {}};
	}
}

bool truncated_page(const Json& root) {
	const auto exceeded = [](const Json& object) {
		const Json* flag = lookup(object, "exceededTransferLimit");
		return flag != nullptr && flag->is_boolean() && flag->get<bool>();
	};
	const Json* properties = lookup(root, "properties");
	return exceeded(root) || (properties != nullptr && exceeded(*properties));
}

std::optional<std::chrono::sys_seconds> spc_time(std::string_view spc_ts) {
	if (spc_ts.size() != 12) {
		return std::nullopt;
	}
	for (const char c : spc_ts) {
		if (c < '0' || c > '9') {
			return std::nullopt;
		}
	}
	const auto digits = [spc_ts](std::size_t at, std::size_t count) {
		unsigned value = 0;
		for (std::size_t i = at; i < at + count; ++i) {
			value = value * 10 + static_cast<unsigned>(spc_ts[i] - '0');
		}
		return value;
	};
	const unsigned year = digits(0, 4);
	const std::chrono::year_month_day date{std::chrono::year{static_cast<int>(year)},
										   std::chrono::month{digits(4, 2)},
										   std::chrono::day{digits(6, 2)}};
	if (year == 0 || !date.ok() || digits(8, 2) > 23 || digits(10, 2) > 59) {
		return std::nullopt;
	}
	return std::chrono::sys_days{date} + std::chrono::hours{digits(8, 2)} +
		   std::chrono::minutes{digits(10, 2)};
}

std::string spc_ts_to_iso8601(std::string_view spc_ts) {
	if (!spc_time(spc_ts)) {
		return std::string{spc_ts};
	}
	return std::format("{}-{}-{}T{}:{}:00Z", spc_ts.substr(0, 4), spc_ts.substr(4, 2),
					   spc_ts.substr(6, 2), spc_ts.substr(8, 2), spc_ts.substr(10, 2));
}

std::optional<LonLat> read_point(const Json& point) {
	if (!point.is_array()) {
		return std::nullopt;
	}
	const glz::generic::array_t& xy = point.get_array();
	if (xy.size() < 2 || !xy[0].is_number() || !xy[1].is_number()) {
		return std::nullopt;
	}
	return LonLat{xy[0].get<double>(), xy[1].get<double>()};
}

/// A ring's points, or no points when the ring or any of its points is
/// unreadable: skipping one point would describe a different polygon.
Polygon read_ring(const Json& ring) {
	Polygon r;
	if (!ring.is_array()) {
		return r;
	}
	const glz::generic::array_t& points = ring.get_array();
	r.reserve(points.size());
	for (const glz::generic& point : points) {
		const std::optional<LonLat> lon_lat = read_point(point);
		if (!lon_lat) {
			return {};
		}
		r.push_back(*lon_lat);
	}
	return r;
}

std::vector<Polygon> parse_rings(const Json& geom) {
	std::vector<Polygon> out;
	const std::string type = json_string(geom, "type");
	const Json* coords_node = lookup(geom, "coordinates");
	if (coords_node == nullptr || !coords_node->is_array()) {
		return out;
	}
	const glz::generic::array_t& coords = coords_node->get_array();

	// Zero area also covers rings of fewer than three points.
	auto push_if_valid = [&out](Polygon ring) {
		const double area = ring_signed_area(ring);
		if (std::isfinite(area) && area != 0.0) {
			out.push_back(std::move(ring));
		}
	};

	if (type == "Polygon") {
		if (!coords.empty()) {
			push_if_valid(read_ring(coords[0])); // outer ring
		}
	} else if (type == "MultiPolygon") {
		for (const glz::generic& poly : coords) {
			if (poly.is_array()) {
				const glz::generic::array_t& poly_arr = poly.get_array();
				if (!poly_arr.empty()) {
					push_if_valid(read_ring(poly_arr[0])); // outer ring of each
				}
			}
		}
	}
	return out;
}

double ring_signed_area(const Polygon& ring) {
	const std::size_t n = ring.size();
	if (n < 3) {
		return 0.0;
	}
	double sum = 0.0;
	for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
		sum += (ring[j].lon * ring[i].lat) - (ring[i].lon * ring[j].lat);
	}
	return sum / 2.0;
}

namespace {

std::vector<Polygon> parse_esri_rings_with_budget(const Json& geom, const Json* reference,
												  std::size_t& remaining_added_points) {
	std::vector<Polygon> out;
	if (!geom.is_object()) {
		return out;
	}
	const Json* rings_node = lookup(geom, "rings");
	if (rings_node == nullptr || !rings_node->is_array()) {
		return out;
	}
	// `{}` or all-null members name no reference: the collection's applies, or
	// none. One that names anything, even an unsupported `wkt`, is checked.
	const auto names_reference = [](const Json* candidate) {
		return candidate != nullptr && candidate->is_object() &&
			   std::ranges::any_of(candidate->get_object(),
								   [](const glz::generic::object_t::value_type& member) {
									   return !member.second.is_null();
								   });
	};
	if (!names_reference(reference)) {
		reference = nullptr;
	}
	if (const Json* local = lookup(geom, "spatialReference"); names_reference(local)) {
		reference = local;
	}
	bool mercator = false;
	if (reference != nullptr) {
		std::optional<double> id = try_json_number_or_numeric_string(*reference, "latestWkid");
		if (!id) {
			id = try_json_number_or_numeric_string(*reference, "wkid");
		}
		const double wkid = id.value_or(0.0);
		mercator = wkid == 3857 || wkid == 102100 || wkid == 102113;
		if (!mercator && wkid != 4326 && wkid != 4269) {
			throw std::runtime_error("Unsupported Esri spatial reference; request outSR=4326");
		}
	}
	const glz::generic::array_t& rings = rings_node->get_array();
	out.reserve(rings.size());
	for (const glz::generic& ring : rings) {
		Polygon r = read_ring(ring);
		if (mercator) {
			validate_mercator(r); // Validate holes too, before the winding filter.
		}
		// Counter-clockwise (positive area in source coordinates) is an Esri hole;
		// zero or non-finite area (an unreadable ring, fewer than 3 points,
		// identical points, collinear vertices, or overflowed coordinates) is not
		// a polygon.
		const double area = ring_signed_area(r);
		if (!std::isfinite(area) || area >= 0.0) {
			continue;
		}
		out.push_back(std::move(r));
	}
	if (mercator) {
		// Preflight the entire geometry before allocating any expanded ring.
		std::size_t remaining = remaining_added_points;
		std::vector<std::size_t> inserted;
		inserted.reserve(out.size());
		for (const Polygon& ring : out) {
			const std::size_t count = mercator_inserted_points(ring, remaining);
			remaining -= count;
			inserted.push_back(count);
		}
		for (std::size_t i = 0; i < out.size(); ++i) {
			out[i] = project_mercator_ring(out[i], inserted[i]);
		}
		remaining_added_points = remaining;
	}
	return out;
}

bool is_number_char(char c) {
	return (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E';
}

/// `body` with each number literal that no double holds (1e999, 1e-999)
/// replaced by `null`, or nullopt when there is none. Text inside strings is
/// left alone, and only tokens that are valid JSON numbers are replaced.
std::optional<std::string> null_out_of_range_numbers(std::string_view body) {
	std::string out;
	std::size_t copied = 0;
	std::size_t i = 0;
	while (i < body.size()) {
		if (body[i] == '"') {
			for (++i; i < body.size() && body[i] != '"'; ++i) {
				if (body[i] == '\\') {
					++i;
				}
			}
			++i;
			continue;
		}
		if (body[i] != '-' && (body[i] < '0' || body[i] > '9')) {
			++i;
			continue;
		}
		std::size_t end = i + 1;
		while (end < body.size() && is_number_char(body[end])) {
			++end;
		}
		double value = 0.0;
		const glz::fast_float::from_chars_result result = glz::fast_float::from_chars(
			body.data() + i, body.data() + end, value, glz::fast_float::chars_format::json);
		if (result.ec == std::errc::result_out_of_range && result.ptr == body.data() + end) {
			out.append(body.substr(copied, i - copied));
			out += "null";
			copied = end;
		}
		i = end;
	}
	if (copied == 0) {
		return std::nullopt;
	}
	out.append(body.substr(copied));
	return out;
}

} // namespace

std::vector<Polygon> parse_esri_rings(const Json& geom, const Json* reference) {
	ProjectionBudget budget;
	return parse_esri_rings_with_budget(geom, reference, budget.remaining_added_points);
}

glz::expected<Json, std::string> parse_root(std::string_view body) {
	Json root{};
	// A view can end mid-buffer, so don't let Glaze assume a terminator after it.
	constexpr JsonReadOptions options{{.null_terminated = false}};
	const glz::error_ctx ec = glz::read<options>(root, body);
	if (ec) {
		// Glaze rejects a number no double holds, but it is valid JSON. Read it
		// as null so one value is unreadable, as the same digits in a string
		// are, instead of losing the whole body.
		if (ec.ec == glz::error_code::parse_number_failure) {
			if (const std::optional<std::string> nulled = null_out_of_range_numbers(body)) {
				constexpr JsonReadOptions owned{{.null_terminated = true}};
				Json rescued{};
				if (!glz::read<owned>(rescued, *nulled)) {
					return rescued;
				}
			}
		}
		std::string message = glz::format_error(ec, body);
		// Embedded NULs must survive std::exception::what() and C-string logging.
		if (message.find('\0') != std::string::npos) {
			std::string printable;
			printable.reserve(message.size());
			for (const char byte : message) {
				if (byte == '\0') {
					printable += "\\0";
				} else {
					printable += byte;
				}
			}
			message = std::move(printable);
		}
		return glz::unexpected(std::move(message));
	}
	return root;
}

glz::expected<Json, std::string> parse_owned_root(const std::string& body) {
	Json root{};
	constexpr JsonReadOptions options{{.null_terminated = true}};
	const glz::error_ctx ec = glz::read<options>(root, body);
	if (!ec) {
		return root;
	}
	// Glaze words some truncations differently when it relies on the
	// terminator, so take parse_root's message, which parse_* throws.
	return parse_root(body);
}

Json parse_root_or_throw(std::string_view body) {
	glz::expected<Json, std::string> root = parse_root(body);
	if (!root) {
		throw std::runtime_error(root.error());
	}
	return std::move(*root);
}

const Json* feature_fields(const Json& feature) {
	// Test the value, not the key: a producer may null the shape it doesn't use.
	for (const char* key : {"properties", "attributes"}) {
		if (const Json* fields = lookup(feature, key); fields != nullptr && fields->is_object()) {
			return fields;
		}
	}
	return nullptr;
}

PayloadGeometryParser::PayloadGeometryParser(const Json& root, ProjectionBudget* shared)
	: reference_(lookup(root, "spatialReference")), budget_(shared != nullptr ? shared : &own_) {}

std::vector<Polygon> PayloadGeometryParser::parse(const Json& geometry) {
	// Esri rings win only when they hold a polygon. A `rings` beside GeoJSON
	// coordinates that holds none, such as null or [[]], is the unused shape.
	const Json* rings = lookup(geometry, "rings");
	if (rings != nullptr && rings->is_array() && !rings->get_array().empty()) {
		std::vector<Polygon> esri =
			parse_esri_rings_with_budget(geometry, reference_, budget_->remaining_added_points);
		if (!esri.empty()) {
			return esri;
		}
	}
	return parse_rings(geometry);
}

std::string first_string(const Json& obj, std::initializer_list<const char*> keys) {
	for (const char* key : keys) {
		std::string value = json_string(obj, key);
		if (!value.empty()) {
			return value;
		}
	}
	return {};
}

std::string first_timestamp(const Json& obj, std::initializer_list<const char*> keys) {
	return spc_ts_to_iso8601(first_string(obj, keys));
}

std::optional<std::int32_t> to_int32(double value) noexcept {
	constexpr double kMin = std::numeric_limits<std::int32_t>::min();
	constexpr double kMax = std::numeric_limits<std::int32_t>::max();
	if (!std::isfinite(value) || value < kMin || value > kMax) {
		return std::nullopt;
	}
	return static_cast<std::int32_t>(value);
}

} // namespace spc::detail
