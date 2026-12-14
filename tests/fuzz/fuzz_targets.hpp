/// @file fuzz_targets.hpp
/// @brief Shared parser fuzzing entrypoints used by both libFuzzer binaries and
/// deterministic CTest corpus replay.

#pragma once

#include "spc/geometry.hpp"
#include "spc/models/convective.hpp"
#include "spc/models/fire_weather.hpp"
#include "spc/models/mesoscale.hpp"
#include "spc/models/outlook.hpp"
#include "spc/models/storm_report.hpp"
#include "spc/models/watch.hpp"

#include <chrono>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace spc::fuzz {

template <typename Features>
void exercise_rings(const Features& features) {
	const double nan = std::numeric_limits<double>::quiet_NaN();
	const double inf = std::numeric_limits<double>::infinity();
	for (const typename Features::value_type& feature : features) {
		(void)point_in_feature(-97.34, 37.69, feature);
		(void)point_in_feature(nan, 0.0, feature);
		(void)point_in_feature(inf, -inf, feature);
	}
}

inline void fuzz_arcgis_geojson(std::string_view body) {
	const auto run = [](const auto& call) {
		try {
			call();
		} catch (const std::runtime_error&) {
		}
	};
	run([&] { exercise_rings(parse_categorical(body, 1).features); });
	run([&] { exercise_rings(parse_probabilistic(body, 1, "tornado").features); });
	run([&] { exercise_rings(parse_conditional_intensity(body, 1, "tornado").features); });
	run([&] { exercise_rings(parse_fire_weather(body, 1, FireWeatherLayer::Outlook).features); });
	run([&] {
		exercise_rings(parse_fire_weather(body, 3, FireWeatherLayer::DryThunderstorm).features);
	});
	run([&] { exercise_rings(parse_mesoscale_discussions(body).discussions); });
	run([&] { exercise_rings(parse_watches(body).watches); });
	run([&] { (void)parse_storm_reports(body).reports.size(); });
}

inline void fuzz_categorical_map(std::string_view body) {
	const Result<CategoricalMap> map = parse_categorical_map(body);
	if (!map) {
		return;
	}
	(void)map->empty();
	(void)map->issued_at();
	(void)map->valid_from();
	(void)map->valid_until();
	(void)map->validity_at(std::chrono::sys_seconds{});
	(void)map->labels_at({-97.34, 37.69});
	(void)map->labels_at({0.0, 0.0});
	(void)map->labels_at({181.0, 0.0});
	(void)map->labels_at({std::numeric_limits<double>::quiet_NaN(), 0.0});
}

inline const Day48Map* baseline_day4_map() {
	static const Result<Day48Map> map = parse_day4_8_map(
		R"({"type":"FeatureCollection","features":[{"type":"Feature","properties":{"DN":15,"LABEL":"0.15","ISSUE":"202605160858","VALID":"202605191200","EXPIRE":"202605201200"},"geometry":{"type":"Polygon","coordinates":[[[-100,34],[-94,34],[-94,40],[-100,40],[-100,34]]]}}]})",
		4);
	return map ? &*map : nullptr;
}

inline void fuzz_day4_8_for_day(std::string_view body, std::int32_t day) {
	try {
		const Day48OutlookPayload raw = parse_day4_8(body, day);
		for (const Day48Feature& feature : raw.features) {
			(void)point_in_feature(-95.99, 36.15, feature);
		}
	} catch (const std::runtime_error&) {
	}
	const Result<Day48Map> map = parse_day4_8_map(body, day);
	if (!map) {
		return;
	}
	const double nan = std::numeric_limits<double>::quiet_NaN();
	const double inf = std::numeric_limits<double>::infinity();
	(void)map->empty();
	(void)map->quiet_reason();
	(void)map->issued_at();
	(void)map->valid_from();
	(void)map->valid_until();
	(void)map->probability_at({-95.99, 36.15});
	(void)map->probability_at({-97.34, 37.69});
	(void)map->probability_at({200.0, 0.0});
	(void)map->probability_at({nan, 0.0});
	(void)map->probability_at({inf, -inf});
	if (const Day48Map* base = baseline_day4_map(); base != nullptr) {
		(void)base->compare_at({-95.99, 36.15}, *map);
		(void)map->compare_at({-95.99, 36.15}, *base);
	}
}

inline void fuzz_day4_8(std::string_view body) {
	const std::int32_t day =
		body.empty() ? 4
					 : 4 + static_cast<std::int32_t>(static_cast<unsigned char>(body.back()) % 5U);
	fuzz_day4_8_for_day(body, day);
}

} // namespace spc::fuzz
