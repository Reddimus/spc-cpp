/// @file convective.hpp
/// @brief Day 4-8 outlooks and conditional intensity.

#pragma once

#include "spc/types.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace spc {

/// One Day 4-8 severe-weather probability area.
struct Day48Feature {
	std::int32_t day = 0;		///< 4..8
	std::string label;			///< raw, e.g. "0.15"
	double probability = 0.0;	///< (0, 1]; SPC draws 0.15 and 0.30
	std::vector<Polygon> rings; ///< every polygon at this probability
	std::string issued_at;		///< UTC, e.g. "2026-05-17T06:10:00Z"; empty if not given
	std::string valid_from;		///< start of the period covered, UTC; empty if not given
	std::string valid_until;	///< end of the period covered, UTC; empty if not given
};

/// A Day 4-8 outlook for one day.
struct Day48OutlookPayload {
	std::int32_t day = 0;				///< 4..8
	std::vector<Day48Feature> features; ///< often empty: SPC draws areas only when confident
};

/// One conditional-intensity group ("CIG1".."CIG3").
struct ConditionalIntensityFeature {
	std::string label;			///< raw, e.g. "CIG1"
	std::uint8_t cig_level = 0; ///< 1..3, higher is stronger if the hazard occurs; 0 if unknown
	std::vector<Polygon> rings; ///< every polygon in the group
	std::string issued_at;		///< UTC, e.g. "2026-05-17T06:10:00Z"; empty if not given
	std::string valid_from;		///< start of the period covered, UTC; empty if not given
	std::string valid_until;	///< end of the period covered, UTC; empty if not given
};

/// A day's conditional-intensity outlook for one hazard.
struct ConditionalIntensityPayload {
	std::int32_t day = 0;							   ///< 1..3
	std::string hazard;								   ///< "tornado", "hail", "wind", or "severe"
	std::vector<ConditionalIntensityFeature> features; ///< empty when SPC drew no groups
};

/// "CIG1", "CIG2", "CIG3" to 1, 2, 3. Returns 0 for anything else.
[[nodiscard]] std::uint8_t cig_severity_from_label(std::string_view label) noexcept;

/// Parse a Day 4-8 outlook from the static GeoJSON feed or an ArcGIS Esri
/// response. Areas with no probability or no rings are skipped.
/// For hole-aware point lookups on static GeoJSON, see `parse_day4_8_map` in `outlook.hpp`.
/// @throws std::runtime_error for invalid JSON or Esri geometry that cannot be converted.
[[nodiscard]] Day48OutlookPayload parse_day4_8(std::string_view body, std::int32_t day);

/// Parse a conditional-intensity layer (GeoJSON or Esri). Polygons without a
/// label are skipped.
/// @throws std::runtime_error for invalid JSON or Esri geometry that cannot be converted.
[[nodiscard]] ConditionalIntensityPayload
parse_conditional_intensity(std::string_view body, std::int32_t day, std::string hazard);

} // namespace spc
