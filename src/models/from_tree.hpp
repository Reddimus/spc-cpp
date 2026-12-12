/// @file from_tree.hpp
/// @brief The product parsers, starting from an already parsed tree.
///
/// The parsers that project Esri rings take the payload's `ProjectionBudget`
/// when `root` is only part of it, such as one page of a paged query.

#pragma once

#include "models/categories.hpp"
#include "models/json.hpp"
#include "spc/models/convective.hpp"
#include "spc/models/fire_weather.hpp"
#include "spc/models/mesoscale.hpp"
#include "spc/models/outlook.hpp"
#include "spc/models/storm_report.hpp"
#include "spc/models/watch.hpp"
#include "spc/types.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

namespace spc::detail {

struct MapReader {
	static void append(CategoricalMap& map, const Json& root);
	static Day48Map extended(const Json& root, std::int32_t day,
							 std::optional<std::chrono::sys_seconds> now);

private:
	static void append_areas(std::vector<MapArea>& areas, const Json& geometry);
};

CategoryIterator categorical_band(const Json& props);

Day48OutlookPayload current_day4_8(const Json& root, std::int32_t day,
								   std::chrono::sys_seconds now);

void append_page(CategoricalOutlookPayload& payload, const Json& root, ProjectionBudget* budget);
void append_page(ProbOutlookPayload& payload, const Json& root, ProjectionBudget* budget);
void append_page(Day48OutlookPayload& payload, const Json& root, ProjectionBudget* budget);
void append_page(ConditionalIntensityPayload& payload, const Json& root, ProjectionBudget* budget);
void append_page(MesoscalePayload& payload, const Json& root, ProjectionBudget* budget);
void append_page(FireWeatherPayload& payload, const Json& root, ProjectionBudget* budget,
				 FireWeatherLayer layer);

template <class Payload>
Payload from_tree(const Json& root, Payload payload) {
	append_page(payload, root, nullptr);
	return payload;
}

StormReportPayload storm_reports_from_tree(const Json& root);

WatchPayload watches_from_tree(const Json& root);

} // namespace spc::detail
