/// @file outlook.hpp
/// @brief Convective outlook maps and Day 1-3 parsers.

#pragma once

#include "spc/error.hpp"
#include "spc/types.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace spc {

/// @cond INTERNAL
namespace detail {
struct MapReader;
struct MapArea {
	LonLat lower{.lon = 180, .lat = 90};
	LonLat upper{.lon = -180, .lat = -90};
	std::vector<Polygon> rings;
	[[nodiscard]] bool contains(LonLat point) const noexcept;
};
} // namespace detail
/// @endcond

/// Where a time falls relative to the forecast period, not the age of the download.
enum class OutlookValidity {
	Unknown,  ///< No period supplied, including an empty collection.
	Upcoming, ///< Before VALID.
	InEffect, ///< From VALID until just before EXPIRE.
	Expired,  ///< At or after EXPIRE.
};

/// A reusable Day 1–3 GeoJSON map. Unlike `point_in_feature`, it excludes holes.
class CategoricalMap {
public:
	/// True when the entire outlook is empty, not just the requested location.
	[[nodiscard]] bool empty() const noexcept;

	/// Distinct matches, lowest first (TSTM before MRGL), or empty outside all areas.
	/// Views refer to static labels. InvalidRequest for nonfinite or out-of-range
	/// coordinates. As with `point_in_polygon`, exact edges can go either way.
	[[nodiscard]] Result<std::vector<std::string_view>> labels_at(LonLat point) const;

	/// Check the UTC interval at a chosen instant, including for saved forecasts.
	[[nodiscard]] OutlookValidity validity_at(std::chrono::sys_seconds time) const noexcept;

	///@{
	/// UTC issuance, start and exclusive end, when supplied by SPC.
	[[nodiscard]] std::optional<std::chrono::sys_seconds> issued_at() const noexcept {
		return issued_;
	}
	[[nodiscard]] std::optional<std::chrono::sys_seconds> valid_from() const noexcept {
		return start_;
	}
	[[nodiscard]] std::optional<std::chrono::sys_seconds> valid_until() const noexcept {
		return end_;
	}
	///@}

private:
	friend struct detail::MapReader;
	std::array<std::vector<detail::MapArea>, 6> bands_;
	std::optional<std::chrono::sys_seconds> issued_, start_, end_;
};

/// Read a complete SPC categorical GeoJSON FeatureCollection. Returns ParseError
/// for unknown bands, malformed rings, truncated pages or conflicting timestamps.
/// ISSUE, VALID and EXPIRE, when present, must be UTC YYYYMMDDHHMM strings.
/// SPC's "No Thunderstorms Forecast" placeholder gives an empty map that keeps its times.
[[nodiscard]] Result<CategoricalMap> parse_categorical_map(std::string_view body);

/// Highest contours at one point for the same forecast period. Missing is not zero.
struct Day48Comparison {
	std::optional<double> earlier; ///< Contour in the original outlook, if any.
	std::optional<double> later;   ///< Contour in the updated outlook, if any.
};

/// One Day 4–8 severe outlook, including its issue and forecast times on quiet days.
class Day48Map {
public:
	/// Forecast day, 4 through 8.
	[[nodiscard]] std::int32_t day() const noexcept { return day_; }
	/// True if SPC drew no probability areas anywhere.
	[[nodiscard]] bool empty() const noexcept { return bands_.empty(); }
	/// SPC's "Potential Too Low" or "Predictability Too Low" on quiet days.
	/// Empty for an unrecognized reason or when contours exist. Refers to static text.
	[[nodiscard]] std::string_view quiet_reason() const noexcept { return reason_; }
	/// Highest contour covering the point (0.15 means 15%), excluding holes. No match is nullopt,
	/// not a probability of zero. Invalid coordinates return InvalidRequest.
	/// As with `point_in_polygon`, exact edges can go either way.
	[[nodiscard]] Result<std::optional<double>> probability_at(LonLat point) const;
	/// Compare with a later issue, even if the day number changed. Returns InvalidRequest
	/// for a different forecast period, a non-later issue or invalid coordinates.
	[[nodiscard]] Result<Day48Comparison> compare_at(LonLat point, const Day48Map& update) const;

	///@{
	/// UTC issuance, start and exclusive end of the forecast.
	[[nodiscard]] std::chrono::sys_seconds issued_at() const noexcept { return issued_; }
	[[nodiscard]] std::chrono::sys_seconds valid_from() const noexcept { return start_; }
	[[nodiscard]] std::chrono::sys_seconds valid_until() const noexcept {
		return start_ + std::chrono::days{1};
	}
	///@}

private:
	friend struct detail::MapReader;
	explicit Day48Map(std::int32_t day) : day_(day) {}
	struct Band {
		double probability;
		std::vector<detail::MapArea> areas;
	};
	std::int32_t day_;
	std::chrono::sys_seconds issued_, start_;
	std::string_view reason_;
	std::vector<Band> bands_;
	[[nodiscard]] std::optional<double> contour_at(LonLat point) const;
};

/// Read one complete static SPC GeoJSON file, including historical outlooks.
/// Checks the issue and 12Z period for `day` (4–8), not freshness against the clock.
/// Missing or inconsistent metadata or malformed polygons return ParseError.
[[nodiscard]] Result<Day48Map> parse_day4_8_map(std::string_view body, std::int32_t day);

/// Categorical label to severity: TSTM and MRGL 1, SLGT 2, ENH 3, MDT 4,
/// HIGH 5. Returns 0 for anything else.
[[nodiscard]] std::uint8_t severity_from_label(std::string_view label) noexcept;

/// Parse a categorical outlook (GeoJSON or Esri). `day_offset` is copied into
/// the payload. Bands with an unknown label or no rings are skipped.
/// @note Prefer parse_categorical_map() for hole-aware, validated lookups.
/// @throws std::runtime_error for invalid JSON or Esri geometry that cannot be converted.
[[nodiscard]] CategoricalOutlookPayload parse_categorical(std::string_view body,
														  std::int32_t day_offset);

/// Parse a probabilistic outlook (GeoJSON or Esri). Probabilities are
/// normalized to [0, 1]; isopleths with no probability or no rings are skipped.
/// @throws std::runtime_error for invalid JSON or Esri geometry that cannot be converted.
[[nodiscard]] ProbOutlookPayload parse_probabilistic(std::string_view body, std::int32_t day_offset,
													 std::string hazard);

} // namespace spc
