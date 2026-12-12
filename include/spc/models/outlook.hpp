/// @file outlook.hpp
/// @brief Day 1-3 categorical and probabilistic outlook parsers.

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

namespace detail {
struct MapReader;
}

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
	struct Area {
		LonLat lower{.lon = 180, .lat = 90};
		LonLat upper{.lon = -180, .lat = -90};
		std::vector<Polygon> rings;
		[[nodiscard]] bool contains(LonLat point) const noexcept;
	};
	std::array<std::vector<Area>, 6> bands_;
	std::optional<std::chrono::sys_seconds> issued_, start_, end_;
};

/// Read a complete SPC categorical GeoJSON FeatureCollection. Returns ParseError
/// for unknown bands, malformed rings, truncated pages or conflicting timestamps.
/// ISSUE, VALID and EXPIRE, when present, must be UTC YYYYMMDDHHMM strings.
[[nodiscard]] Result<CategoricalMap> parse_categorical_map(std::string_view body);

/// Categorical label to severity: TSTM and MRGL 1, SLGT 2, ENH 3, MDT 4,
/// HIGH 5. Returns 0 for anything else.
[[nodiscard]] std::uint8_t severity_from_label(std::string_view label) noexcept;

/// Parse a categorical outlook (GeoJSON or Esri). `day_offset` is copied into
/// the payload. Bands with an unknown label or no rings are skipped.
/// @throws std::runtime_error for invalid JSON or Esri geometry that cannot be converted.
[[nodiscard]] CategoricalOutlookPayload parse_categorical(std::string_view body,
														  std::int32_t day_offset);

/// Parse a probabilistic outlook (GeoJSON or Esri). Probabilities are
/// normalized to [0, 1]; isopleths with no probability or no rings are skipped.
/// @throws std::runtime_error for invalid JSON or Esri geometry that cannot be converted.
[[nodiscard]] ProbOutlookPayload parse_probabilistic(std::string_view body, std::int32_t day_offset,
													 std::string hazard);

} // namespace spc
