/// @file storm_report.hpp
/// @brief NWS Local Storm Reports (points, not polygons).

#pragma once

#include "spc/types.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace spc {

/// One Local Storm Report: something observed at a place and time.
struct StormReport {
	LonLat location;		///< (0, 0) when the report has no position
	std::string type;		///< LSR code, e.g. "T" (tornado), "H" (hail)
	std::string type_text;	///< e.g. "TORNADO", "HAIL"
	double magnitude = 0.0; ///< in `unit`, e.g. 1.75 inches of hail; 0 when not given
	std::string unit;		///< as reported, e.g. "Inch", "MPH"; empty when none
	std::string city;		///< place, often relative, e.g. "3 ENE Stotesbury"
	std::string county;		///< e.g. "Vernon"
	std::string state;		///< two-letter code, e.g. "MO"
	std::string wfo;		///< issuing NWS office, e.g. "ICT"
	std::string source;		///< who reported it, e.g. "Trained Spotter"
	std::string remark;		///< free-text details; may be empty
	std::string valid_at;	///< when it happened, UTC, e.g. "2024-04-26T23:07:00Z"
};

/// Storm reports in the order IEM returned them.
struct StormReportPayload {
	std::vector<StormReport> reports; ///< empty when none matched
};

/// Parse IEM's `lsr.geojson`.
/// @throws std::runtime_error if `body` is not valid JSON.
[[nodiscard]] StormReportPayload parse_storm_reports(std::string_view body);

} // namespace spc
