/// @file mesoscale.hpp
/// @brief Mesoscale discussions: identity, link, and area. The discussion
/// text itself is not fetched.

#pragma once

#include "spc/types.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace spc {

/// One active mesoscale discussion.
struct MesoscaleDiscussion {
	std::string name;			///< e.g. "MD 0746"
	std::string folder_path;	///< e.g. "MD 0746 Active Till 0945 UTC"
	std::string url;			///< the discussion page on spc.noaa.gov
	std::vector<Polygon> rings; ///< the area the discussion covers
};

/// The mesoscale discussions active now.
struct MesoscalePayload {
	std::vector<MesoscaleDiscussion> discussions; ///< empty when none are active
};

/// Parse the mesoscale-discussion layer (Esri or GeoJSON). The "NoArea"
/// placeholder NOAA publishes when nothing is active is skipped, so an empty
/// result means no active discussions.
/// @throws std::runtime_error for invalid JSON or Esri geometry that cannot be converted.
[[nodiscard]] MesoscalePayload parse_mesoscale_discussions(std::string_view body);

} // namespace spc
