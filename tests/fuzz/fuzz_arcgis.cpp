/// @file fuzz_arcgis.cpp
/// @brief libFuzzer harness for ArcGIS, GeoJSON, and IEM payload parsers.

#include "fuzz_targets.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const std::string_view body = size == 0
									  ? std::string_view{}
									  : std::string_view{reinterpret_cast<const char*>(data), size};
	spc::fuzz::fuzz_arcgis_geojson(body);
	return 0;
}
