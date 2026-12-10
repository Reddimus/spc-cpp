/// @file fire_weather.hpp
/// @brief Fire-weather outlooks.

#pragma once

#include "spc/types.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace spc {

/// The NOAA layer a fire-weather feature came from.
enum class FireWeatherLayer : std::uint8_t {
	Outlook,		 ///< days 1-2: elevated, critical, extremely critical
	DryThunderstorm, ///< days 1-8
	WindLowHumidity, ///< days 3-8
};

/// One fire-weather area.
struct FireWeatherFeature {
	std::int32_t day = 0;							   ///< 1..8
	FireWeatherLayer layer{FireWeatherLayer::Outlook}; ///< the NOAA layer it came from
	std::string label;			///< e.g. "ELEV", "CRIT", "EXTM", "IDRT", "SDRT"
	std::uint8_t severity = 0;	///< ELEV 1, CRIT 2, EXTM 3; 0 otherwise
	double probability = 0.0;	///< days 3-8, normalized to [0, 1]; 0 on days 1-2
	std::vector<Polygon> rings; ///< every polygon in the area
	std::string issued_at;		///< UTC, e.g. "2026-05-17T06:10:00Z"; empty if not given
	std::string valid_from;		///< start of the period covered, UTC; empty if not given
	std::string valid_until;	///< end of the period covered, UTC; empty if not given
};

/// A day's fire-weather areas.
struct FireWeatherPayload {
	std::int32_t day = 0;					  ///< 1..8
	std::vector<FireWeatherFeature> features; ///< empty when no area is drawn
};

/// ELEV 1, CRIT 2, EXTM 3. Dry-thunderstorm labels and anything else map to 0.
[[nodiscard]] std::uint8_t fire_severity_from_label(std::string_view label) noexcept;

/// Parse one fire-weather layer (Esri or GeoJSON). No-risk polygons, and
/// day 1-2 polygons with neither a label nor a known `dn` band, are skipped.
///
/// `layer` is required because days 1 and 2 carry only a numeric `dn` band,
/// and the outlook (5 ELEV, 8 CRIT, 10 EXTM) and dry-thunderstorm (5 IDRT,
/// 8 SDRT) layers reuse the same numbers. Days 3-8 report probabilities.
/// @throws std::runtime_error for invalid JSON or Esri geometry that cannot be converted.
[[nodiscard]] FireWeatherPayload parse_fire_weather(std::string_view body, std::int32_t day,
													FireWeatherLayer layer);

} // namespace spc
