/// @file test_geometry.cpp
/// @brief Point-in-polygon tests.

#include "spc/geometry.hpp"
#include "spc/models/convective.hpp"
#include "spc/models/fire_weather.hpp"
#include "spc/models/mesoscale.hpp"
#include "spc/models/outlook.hpp"
#include "spc/models/watch.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <gtest/gtest.h>
#include <numbers>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace spc;

struct SplitMix64 {
	std::uint64_t state;

	std::uint64_t next() noexcept {
		std::uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
		z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
		z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
		return z ^ (z >> 31);
	}

	double uniform(double lo, double hi) noexcept {
		return lo + (hi - lo) * (static_cast<double>(next() >> 11) * (1.0 / 9007199254740992.0));
	}
};

Polygon make_star_ring(SplitMix64& rng, LonLat center, double r_min, double r_max,
					   std::size_t vertices, bool closed, bool reverse_winding) {
	Polygon ring;
	ring.reserve(vertices + (closed ? 1U : 0U));
	const double phase = rng.uniform(0.0, 2.0 * std::numbers::pi);
	for (std::size_t i = 0; i < vertices; ++i) {
		const double angle = phase + (2.0 * std::numbers::pi * static_cast<double>(i) /
									  static_cast<double>(vertices));
		const double radius = rng.uniform(r_min, r_max);
		ring.push_back(
			{center.lon + radius * std::cos(angle), center.lat + radius * std::sin(angle)});
	}
	if (reverse_winding) {
		std::ranges::reverse(ring);
	}
	if (closed) {
		ring.push_back(ring.front());
	}
	return ring;
}

std::string ring_to_json(const Polygon& ring) {
	std::string out = "[";
	for (std::size_t i = 0; i < ring.size(); ++i) {
		if (i > 0) {
			out += ',';
		}
		out += std::format("[{:.9f},{:.9f}]", ring[i].lon, ring[i].lat);
	}
	out += ']';
	return out;
}

TEST(Geometry, Square) {
	// Unit square centered at (0,0).
	const Polygon square = {{-1.0, -1.0}, {1.0, -1.0}, {1.0, 1.0}, {-1.0, 1.0}, {-1.0, -1.0}};
	EXPECT_TRUE(point_in_polygon(0.0, 0.0, square));
	EXPECT_TRUE(point_in_polygon(0.5, 0.5, square));
	EXPECT_FALSE(point_in_polygon(1.5, 0.0, square));
	EXPECT_FALSE(point_in_polygon(-1.5, 0.0, square));
	EXPECT_FALSE(point_in_polygon(0.0, 1.5, square));
}

TEST(Geometry, TriangleOverOklahoma) {
	// Triangle approximately covering western OK (lon -103..-98, lat 34..37).
	const Polygon ok_tri = {{-103.0, 34.0}, {-98.0, 34.0}, {-100.5, 37.0}, {-103.0, 34.0}};
	EXPECT_TRUE(point_in_polygon(-100.0, 35.0, ok_tri));  // central OK
	EXPECT_FALSE(point_in_polygon(-97.0, 35.0, ok_tri));  // just east of triangle
	EXPECT_FALSE(point_in_polygon(-100.0, 32.0, ok_tri)); // too far south
}

/// A point is in a feature when it is in any of its rings.
template <typename Feature>
void expect_membership_for() {
	Feature feature;
	feature.rings.push_back({{0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {0.0, 1.0}, {0.0, 0.0}});
	feature.rings.push_back({{10.0, 10.0}, {11.0, 10.0}, {11.0, 11.0}, {10.0, 11.0}, {10.0, 10.0}});
	EXPECT_TRUE(point_in_feature(0.5, 0.5, feature));
	EXPECT_TRUE(point_in_feature(10.5, 10.5, feature));
	EXPECT_FALSE(point_in_feature(5.0, 5.0, feature));
}

TEST(Geometry, EveryFeatureTypeWithRingsSupportsMembership) {
	expect_membership_for<OutlookFeature>();
	expect_membership_for<ProbOutlookFeature>();
	expect_membership_for<Day48Feature>();
	expect_membership_for<ConditionalIntensityFeature>();
	expect_membership_for<FireWeatherFeature>();
	expect_membership_for<MesoscaleDiscussion>();
	expect_membership_for<Watch>();
}

TEST(Geometry, EmptyShapesContainNothing) {
	EXPECT_FALSE(point_in_polygon(0.0, 0.0, Polygon{}));
	EXPECT_FALSE(point_in_feature(0.0, 0.0, OutlookFeature{}));
}

TEST(Geometry, DegenerateSegmentsContainNothing) {
	const Polygon single{{0.0, 0.0}};
	EXPECT_FALSE(point_in_polygon(0.0, 0.0, single));
	EXPECT_FALSE(point_in_polygon(-1.0, 0.0, single));

	const Polygon segment{{-98.1, 34.1}, {-94.3, 38.7}};
	EXPECT_FALSE(point_in_polygon(-95.95217391304348, 36.7, segment));
	EXPECT_FALSE(point_in_polygon(-99.0, 36.7, segment));
}

TEST(Geometry, PropertyInvariantsUnderShiftScaleWindingAndBbox) {
	SplitMix64 rng{0x50c2026ULL};
	for (int trial = 0; trial < 64; ++trial) {
		const LonLat center{rng.uniform(-150.0, 150.0), rng.uniform(-60.0, 60.0)};
		const double r_min = rng.uniform(0.5, 4.0);
		const std::size_t n = 3U + static_cast<std::size_t>(rng.next() % 8U);
		const Polygon open = make_star_ring(rng, center, r_min, r_min * 1.7, n, false, false);
		Polygon closed = open;
		closed.push_back(closed.front());
		Polygon reversed = open;
		std::ranges::reverse(reversed);

		const double dx = rng.uniform(-25.0, 25.0);
		const double dy = rng.uniform(-25.0, 25.0);
		const double scale = rng.uniform(0.25, 3.5);
		Polygon transformed;
		transformed.reserve(open.size());
		double min_x = open[0].lon, max_x = open[0].lon, min_y = open[0].lat, max_y = open[0].lat;
		for (const LonLat p : open) {
			min_x = std::min(min_x, p.lon);
			max_x = std::max(max_x, p.lon);
			min_y = std::min(min_y, p.lat);
			max_y = std::max(max_y, p.lat);
			transformed.push_back({(p.lon + dx) * scale, (p.lat + dy) * scale});
		}

		const double angle = rng.uniform(0.0, 2.0 * std::numbers::pi);
		const LonLat inside_pt{center.lon + 0.35 * r_min * std::cos(angle),
							   center.lat + 0.35 * r_min * std::sin(angle)};
		const LonLat outside_pts[] = {
			{min_x - 0.1, center.lat},
			{max_x + 0.1, center.lat},
			{center.lon, min_y - 0.1},
			{center.lon, max_y + 0.1},
		};
		for (const LonLat probe : {center, inside_pt}) {
			EXPECT_TRUE(point_in_polygon(probe.lon, probe.lat, open));
			EXPECT_TRUE(point_in_polygon(probe.lon, probe.lat, closed));
			EXPECT_TRUE(point_in_polygon(probe.lon, probe.lat, reversed));
			EXPECT_TRUE(
				point_in_polygon((probe.lon + dx) * scale, (probe.lat + dy) * scale, transformed));
		}
		for (const LonLat probe : outside_pts) {
			EXPECT_FALSE(point_in_polygon(probe.lon, probe.lat, open));
			EXPECT_FALSE(point_in_polygon(probe.lon, probe.lat, closed));
			EXPECT_FALSE(point_in_polygon(probe.lon, probe.lat, reversed));
			EXPECT_FALSE(
				point_in_polygon((probe.lon + dx) * scale, (probe.lat + dy) * scale, transformed));
		}
	}
}

TEST(Geometry, PropertyDegenerateAndCollinearRingsContainNothing) {
	SplitMix64 rng{0xde9e4a7eULL};
	for (int trial = 0; trial < 32; ++trial) {
		const LonLat base{rng.uniform(-120.0, 120.0), rng.uniform(-50.0, 50.0)};
		const Polygon repeated(4U, base);
		EXPECT_FALSE(point_in_polygon(base.lon, base.lat, repeated));
		EXPECT_FALSE(point_in_polygon(base.lon + 0.5, base.lat, repeated));

		const double dir_x = trial == 0 ? 1.5 : (trial == 1 ? 0.0 : rng.uniform(0.5, 2.0));
		const double dir_y = trial == 0 ? 0.0 : (trial == 1 ? 1.5 : rng.uniform(-2.0, 2.0));
		Polygon collinear;
		for (int i = 0; i < 5; ++i) {
			const double t = static_cast<double>(i) * 0.25;
			collinear.push_back({base.lon + t * dir_x, base.lat + t * dir_y});
		}
		collinear.push_back(collinear.front());
		const LonLat mid{base.lon + 0.5 * dir_x, base.lat + 0.5 * dir_y};
		EXPECT_FALSE(point_in_polygon(mid.lon - 0.5, mid.lat, collinear));
		EXPECT_FALSE(point_in_polygon(mid.lon + 0.5, mid.lat, collinear));
		EXPECT_FALSE(point_in_polygon(base.lon - dir_y, base.lat + dir_x, collinear));
	}
}

TEST(Geometry, PropertyHoleExclusionAndIslandInclusionAcrossWindings) {
	SplitMix64 rng{0x151a4dULL};
	const std::vector<std::string_view> kEnh{"ENH"};
	const std::vector<std::string_view> kNone{};
	for (int trial = 0; trial < 24; ++trial) {
		const LonLat center{rng.uniform(-160.0, 160.0), rng.uniform(-70.0, 70.0)};
		const double s = rng.uniform(0.6, 4.0);
		const std::size_t n = 5U + static_cast<std::size_t>(rng.next() % 4U);
		const Polygon outer =
			make_star_ring(rng, center, 0.88 * s, 1.0 * s, n, true, (rng.next() & 1U) != 0U);
		const Polygon hole =
			make_star_ring(rng, center, 0.44 * s, 0.50 * s, n, true, (rng.next() & 1U) != 0U);
		const Polygon island =
			make_star_ring(rng, center, 0.15 * s, 0.20 * s, n, true, (rng.next() & 1U) != 0U);
		const std::string geojson = std::format(
			R"({{"type":"FeatureCollection","features":[{{"type":"Feature","properties":{{"LABEL":"ENH"}},"geometry":{{"type":"MultiPolygon","coordinates":[[{},{}],[{}]]}}}}]}})",
			ring_to_json(outer), ring_to_json(hole), ring_to_json(island));
		const Result<CategoricalMap> map = parse_categorical_map(geojson);
		ASSERT_TRUE(map) << map.error().message;

		const double theta = rng.uniform(0.0, 2.0 * std::numbers::pi);
		const LonLat on_island = center;
		const LonLat in_hole{center.lon + 0.28 * s * std::cos(theta),
							 center.lat + 0.28 * s * std::sin(theta)};
		const LonLat in_outer{center.lon + 0.62 * s * std::cos(theta),
							  center.lat + 0.62 * s * std::sin(theta)};
		const LonLat outside{center.lon + 1.15 * s * std::cos(theta),
							 center.lat + 1.15 * s * std::sin(theta)};

		EXPECT_EQ(map->labels_at(on_island), kEnh);
		EXPECT_EQ(map->labels_at(in_hole), kNone);
		EXPECT_EQ(map->labels_at(in_outer), kEnh);
		EXPECT_EQ(map->labels_at(outside), kNone);
	}
}

} // namespace
