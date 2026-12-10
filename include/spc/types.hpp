/// @file types.hpp
/// @brief Day 1-3 convective outlook types.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace spc {

/// A (lon, lat) pair in GeoJSON / WGS84 order.
struct LonLat {
	double lon = 0.0; ///< degrees east; negative in the US
	double lat = 0.0; ///< degrees north
};

/// One polygon's outer ring. Holes are not kept.
using Polygon = std::vector<LonLat>;

/// One categorical outlook band.
struct OutlookFeature {
	std::string label;			///< "TSTM", "MRGL", "SLGT", "ENH", "MDT", or "HIGH"
	std::uint8_t severity = 0;	///< TSTM/MRGL 1, SLGT 2, ENH 3, MDT 4, HIGH 5
	std::vector<Polygon> rings; ///< every polygon in the band
	std::string issued_at;		///< UTC, e.g. "2026-05-17T06:10:00Z"; empty if not given
	std::string valid_from;		///< start of the period covered, UTC; empty if not given
	std::string valid_until;	///< end of the period covered, UTC; empty if not given
};

/// One probabilistic isopleth (tornado, hail, wind, or day 3 severe).
struct ProbOutlookFeature {
	std::string hazard;			///< "tornado", "hail", "wind", or "severe"
	double probability = 0.0;	///< (0, 1], e.g. 0.15 for the 15% line
	std::vector<Polygon> rings; ///< every polygon at this probability
	std::string issued_at;		///< UTC, e.g. "2026-05-17T06:10:00Z"; empty if not given
	std::string valid_from;		///< start of the period covered, UTC; empty if not given
	std::string valid_until;	///< end of the period covered, UTC; empty if not given
};

/// A day's categorical outlook.
struct CategoricalOutlookPayload {
	std::int32_t day_offset = 0;		  ///< 1..3
	std::vector<OutlookFeature> features; ///< empty when SPC forecasts no thunderstorms
};

/// A day's probabilistic outlook for one hazard.
struct ProbOutlookPayload {
	std::int32_t day_offset = 0;			  ///< 1..3
	std::string hazard;						  ///< "tornado", "hail", "wind", or "severe"
	std::vector<ProbOutlookFeature> features; ///< empty when SPC drew none
};

} // namespace spc
