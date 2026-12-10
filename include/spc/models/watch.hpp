/// @file watch.hpp
/// @brief SPC tornado and severe-thunderstorm watches.

#pragma once

#include "spc/types.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace spc {

/// One SPC tornado or severe-thunderstorm watch.
struct Watch {
	std::int32_t number = 0;		  ///< e.g. 139; numbering restarts each year
	std::int32_t year = 0;			  ///< with `number`, identifies the watch
	std::string type;				  ///< "TOR" or "SVR"
	std::string sel;				  ///< SEL product id, e.g. "SEL9"
	bool is_pds = false;			  ///< Particularly Dangerous Situation
	double max_hail_size = 0.0;		  ///< largest hail expected, inches
	double max_wind_gust_knots = 0.0; ///< strongest gust expected
	std::string spc_url;			  ///< the watch page on spc.noaa.gov
	std::string issued_at;			  ///< UTC, e.g. "2024-04-26T15:10:00Z"
	std::string expires_at;			  ///< UTC, same format
	std::vector<Polygon> rings;		  ///< the watch area
};

/// Watches from IEM.
struct WatchPayload {
	std::vector<Watch> watches; ///< empty when none were in effect
};

/// Parse IEM's `spcwatch` GeoJSON.
/// @throws std::runtime_error for invalid JSON or Esri geometry that cannot be converted.
[[nodiscard]] WatchPayload parse_watches(std::string_view body);

} // namespace spc
