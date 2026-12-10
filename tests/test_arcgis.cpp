/// @file test_arcgis.cpp
/// @brief Esri-vs-GeoJSON parity over the captured fixtures, and the product
/// parsers.
///
/// ArcGIS serves the same layer as Esri rings (f=json) and GeoJSON
/// (f=geojson). `parse_esri_rings` must describe the same areas as
/// `parse_rings`, so these tests compare point membership.

#include "models/json.hpp"
#include "spc/geometry.hpp"
#include "spc/models/convective.hpp"
#include "spc/models/fire_weather.hpp"
#include "spc/models/mesoscale.hpp"
#include "spc/models/outlook.hpp"
#include "spc/models/storm_report.hpp"
#include "spc/models/watch.hpp"
#include "support/fixtures.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <future>
#include <gtest/gtest.h>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace spc;
using detail::Json;
using test::read_fixture;

// Even-odd union membership (hole-correct).
bool inside_any(double lon, double lat, const std::vector<Polygon>& rings) {
	bool in = false;
	for (const Polygon& r : rings) {
		if (point_in_polygon(lon, lat, r)) {
			in = !in;
		}
	}
	return in;
}

// Distance in coordinate units from a point to the nearest ring edge.
double dist_to_boundary(double px, double py, const std::vector<Polygon>& rings) {
	double best = 1e18;
	for (const Polygon& r : rings) {
		const std::size_t n = r.size();
		for (std::size_t i = 0; i < n; ++i) {
			const LonLat a = r[i];
			const LonLat b = r[(i + 1) % n];
			const double vx = b.lon - a.lon;
			const double vy = b.lat - a.lat;
			const double wx = px - a.lon;
			const double wy = py - a.lat;
			const double len2 = vx * vx + vy * vy;
			double t = len2 > 0.0 ? (wx * vx + wy * vy) / len2 : 0.0;
			t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
			const double dx = px - (a.lon + t * vx);
			const double dy = py - (a.lat + t * vy);
			const double d = std::sqrt(dx * dx + dy * dy);
			if (d < best) {
				best = d;
			}
		}
	}
	return best;
}

// ArcGIS quantizes the two formats separately, so their vertices differ by up
// to ~1.3 m and exact ring equality is impossible. Membership is what callers
// rely on: every grid point more than ~5 m from either boundary must
// classify the same way. A dropped band, a kept hole, or a wrong winding
// flips whole regions and fails this.
TEST(ArcGISParity, EsriRingsMatchGeoJsonForDay1Categorical) {
	const CategoricalOutlookPayload gj =
		parse_categorical(read_fixture("arcgis_day1_categorical.geojson"), 1);
	ASSERT_GT(gj.features.size(), 0u);

	const glz::expected<Json, std::string> root =
		detail::parse_root(read_fixture("arcgis_day1_categorical.esri.json"));
	ASSERT_TRUE(root.has_value());
	const Json* feats = detail::lookup(*root, "features");
	ASSERT_NE(feats, nullptr);
	ASSERT_TRUE(feats->is_array());

	// ~5 m skip band (deg). Well above the ~1.3 m format quantization, far
	// below any SPC outlook feature size.
	constexpr double kSkip = 5.0e-5;

	std::size_t esri_bands = 0;
	std::size_t probe_agree = 0;
	std::size_t probe_compared = 0;
	for (const glz::generic& feat : feats->get_array()) {
		const Json* attrs = detail::lookup(feat, "attributes");
		const Json* geom = detail::lookup(feat, "geometry");
		if (attrs == nullptr || geom == nullptr) {
			continue;
		}
		const std::string label = detail::json_string(*attrs, "label");
		if (severity_from_label(label) == 0) {
			continue;
		}
		const std::vector<Polygon> esri_rings = detail::parse_esri_rings(*geom);
		ASSERT_FALSE(esri_rings.empty()) << "Esri band " << label << " parsed no rings";
		++esri_bands;

		const OutlookFeature* g = nullptr;
		for (const OutlookFeature& f : gj.features) {
			if (f.label == label) {
				g = &f;
				break;
			}
		}
		ASSERT_NE(g, nullptr) << "GeoJSON parse missing band " << label;

		// Bounding box of the GeoJSON band, padded.
		double minx = 1e18;
		double miny = 1e18;
		double maxx = -1e18;
		double maxy = -1e18;
		for (const Polygon& r : g->rings) {
			for (const LonLat& p : r) {
				minx = std::min(minx, p.lon);
				maxx = std::max(maxx, p.lon);
				miny = std::min(miny, p.lat);
				maxy = std::max(maxy, p.lat);
			}
		}
		const double pad = 0.5;
		minx -= pad;
		maxx += pad;
		miny -= pad;
		maxy += pad;

		// 60x60 grid over the band's bbox.
		constexpr int kN = 60;
		for (int ix = 0; ix <= kN; ++ix) {
			for (int iy = 0; iy <= kN; ++iy) {
				const double px = minx + (maxx - minx) * (static_cast<double>(ix) / kN);
				const double py = miny + (maxy - miny) * (static_cast<double>(iy) / kN);
				// Skip the fuzzy ~1 m boundary band of EITHER encoding.
				if (dist_to_boundary(px, py, g->rings) < kSkip ||
					dist_to_boundary(px, py, esri_rings) < kSkip) {
					continue;
				}
				++probe_compared;
				if (inside_any(px, py, g->rings) == inside_any(px, py, esri_rings)) {
					++probe_agree;
				}
			}
		}
	}
	EXPECT_GT(esri_bands, 0u);
	EXPECT_EQ(esri_bands, gj.features.size())
		<< "different severity-band count between Esri and GeoJSON";
	EXPECT_GT(probe_compared, 100u) << "too few clear-of-boundary probes to be meaningful";
	EXPECT_EQ(probe_agree, probe_compared)
		<< "Esri vs GeoJSON disagreed on " << (probe_compared - probe_agree) << "/"
		<< probe_compared << " probes clear of the boundary";
}

// Grid-probe membership agreement between two ring sets, on the same terms as
// the day 1 categorical test above.
struct MembershipProbe {
	std::size_t compared = 0;
	std::size_t agreed = 0;
};

void probe_membership(const std::vector<Polygon>& reference, const std::vector<Polygon>& candidate,
					  MembershipProbe& probe) {
	constexpr double kSkip = 5.0e-5;
	constexpr int kN = 40;

	double minx = 1e18;
	double miny = 1e18;
	double maxx = -1e18;
	double maxy = -1e18;
	for (const Polygon& r : reference) {
		for (const LonLat& p : r) {
			minx = std::min(minx, p.lon);
			maxx = std::max(maxx, p.lon);
			miny = std::min(miny, p.lat);
			maxy = std::max(maxy, p.lat);
		}
	}
	const double pad = 0.5;
	minx -= pad;
	maxx += pad;
	miny -= pad;
	maxy += pad;

	for (int ix = 0; ix <= kN; ++ix) {
		for (int iy = 0; iy <= kN; ++iy) {
			const double px = minx + (maxx - minx) * (static_cast<double>(ix) / kN);
			const double py = miny + (maxy - miny) * (static_cast<double>(iy) / kN);
			if (dist_to_boundary(px, py, reference) < kSkip ||
				dist_to_boundary(px, py, candidate) < kSkip) {
				continue;
			}
			++probe.compared;
			if (inside_any(px, py, reference) == inside_any(px, py, candidate)) {
				++probe.agreed;
			}
		}
	}
}

TEST(ArcGISParity, EveryCapturedEsriFixtureMatchesItsGeoJsonTwin) {
	struct Pair {
		std::string stem;
		std::int32_t day;
		std::string hazard; ///< empty for the categorical layers
	};
	const std::vector<Pair> pairs = {
		{"arcgis_day1_categorical", 1, ""},	  {"arcgis_day2_categorical", 2, ""},
		{"arcgis_day3_categorical", 3, ""},	  {"arcgis_day1_prob_tornado", 1, "tornado"},
		{"arcgis_day1_prob_hail", 1, "hail"}, {"arcgis_day1_prob_wind", 1, "wind"},
		{"arcgis_day2_prob_wind", 2, "wind"},
	};

	for (const Pair& pair : pairs) {
		// Band (label or probability, plus times) -> rings, through the public
		// parser, which reads either format.
		const auto bands = [&pair](const std::string& body) {
			std::vector<std::pair<std::string, std::vector<Polygon>>> out;
			if (pair.hazard.empty()) {
				for (const OutlookFeature& f : parse_categorical(body, pair.day).features) {
					out.emplace_back(std::format("{} {} {} {}", f.label, f.issued_at, f.valid_from,
												 f.valid_until),
									 f.rings);
				}
			} else {
				for (const ProbOutlookFeature& f :
					 parse_probabilistic(body, pair.day, pair.hazard).features) {
					EXPECT_GT(f.probability, 0.0) << pair.stem;
					EXPECT_LT(f.probability, 1.0) << pair.stem;
					// Isopleths have no label; the probability identifies the band.
					out.emplace_back(std::format("{:.6f} {} {} {}", f.probability, f.issued_at,
												 f.valid_from, f.valid_until),
									 f.rings);
				}
			}
			return out;
		};
		const std::vector<std::pair<std::string, std::vector<Polygon>>> reference =
			bands(read_fixture(pair.stem + ".geojson"));
		const std::vector<std::pair<std::string, std::vector<Polygon>>> esri =
			bands(read_fixture(pair.stem + ".esri.json"));
		ASSERT_GT(reference.size(), 0u) << pair.stem;
		ASSERT_EQ(esri.size(), reference.size())
			<< pair.stem << ": Esri and GeoJSON disagree on the band set";

		MembershipProbe probe;
		for (std::size_t i = 0; i < reference.size(); ++i) {
			EXPECT_EQ(esri[i].first, reference[i].first) << pair.stem;
			ASSERT_FALSE(esri[i].second.empty()) << pair.stem << " band " << esri[i].first;
			probe_membership(reference[i].second, esri[i].second, probe);
		}

		EXPECT_GT(probe.compared, 100u) << pair.stem << ": too few clear-of-boundary probes";
		EXPECT_EQ(probe.agreed, probe.compared)
			<< pair.stem << ": Esri vs GeoJSON disagreed on " << (probe.compared - probe.agreed)
			<< "/" << probe.compared << " unambiguous interior/exterior probes";
	}
}

TEST(Models, Day48ParsesStaticGeoJson) {
	const Day48OutlookPayload p = parse_day4_8(read_fixture("day4prob.nolyr.geojson"), 4);
	EXPECT_EQ(p.day, 4);
	ASSERT_GT(p.features.size(), 0u);
	for (const Day48Feature& f : p.features) {
		EXPECT_FALSE(f.label.empty());
		EXPECT_GT(f.probability, 0.0);
		EXPECT_LE(f.probability, 1.0);
		EXPECT_FALSE(f.rings.empty());
	}
}

TEST(Models, Day48ParsesNonemptySyntheticArcGisResponse) {
	const Day48OutlookPayload payload =
		parse_day4_8(read_fixture("arcgis_day4_8_nonempty.synthetic.json"), 4);
	ASSERT_EQ(payload.features.size(), 1u);
	EXPECT_EQ(payload.features[0].day, 4);
	EXPECT_DOUBLE_EQ(payload.features[0].probability, 0.15);
	EXPECT_FALSE(payload.features[0].rings.empty());
}

TEST(Models, ConditionalIntensityCigMapper) {
	EXPECT_EQ(cig_severity_from_label("CIG1"), 1);
	EXPECT_EQ(cig_severity_from_label("CIG2"), 2);
	EXPECT_EQ(cig_severity_from_label("CIG3"), 3);
	EXPECT_EQ(cig_severity_from_label("SLGT"), 0); // NOT the categorical scale
	const ConditionalIntensityPayload p = parse_conditional_intensity(
		read_fixture("arcgis_day1_torn_conditional_intensity.esri.json"), 1, "tornado");
	ASSERT_GT(p.features.size(), 0u);
	EXPECT_EQ(p.features[0].label, "CIG1");
	EXPECT_EQ(p.features[0].cig_level, 1);
	EXPECT_FALSE(p.features[0].rings.empty());
}

TEST(Models, FireWeatherOwnSeverityMapper) {
	EXPECT_EQ(fire_severity_from_label("ELEV"), 1);
	EXPECT_EQ(fire_severity_from_label("CRIT"), 2);
	EXPECT_EQ(fire_severity_from_label("EXTM"), 3);
	EXPECT_EQ(fire_severity_from_label("SLGT"), 0); // not categorical
	const FireWeatherPayload p = parse_fire_weather(
		read_fixture("arcgis_day1_fire_weather.esri.json"), 1, FireWeatherLayer::Outlook);
	EXPECT_EQ(p.day, 1);
	ASSERT_EQ(p.features.size(), 3u);
	EXPECT_EQ(p.features[0].label, "ELEV");
	EXPECT_EQ(p.features[0].severity, 1);
	EXPECT_EQ(p.features[1].label, "CRIT");
	EXPECT_EQ(p.features[1].severity, 2);
	EXPECT_EQ(p.features[2].label, "EXTM");
	EXPECT_EQ(p.features[2].severity, 3);
	for (const FireWeatherFeature& f : p.features) {
		EXPECT_FALSE(f.rings.empty());
	}
}

TEST(Models, FireWeatherLayerIsTheOnlyThingThatDisambiguatesDayOneAndTwoDn) {
	// Days 1 and 2 carry only dn (5/8/10), which both layers use with
	// different meanings, so the caller has to name the layer.
	for (const std::string& name : {std::string{"arcgis_day1_fire_weather.esri.json"},
									std::string{"arcgis_day2_fire_weather.esri.json"}}) {
		const std::string body = read_fixture(name);
		EXPECT_EQ(body.find("LABEL"), std::string::npos) << name;
		EXPECT_EQ(body.find("\"label\""), std::string::npos) << name;

		const std::int32_t day = name.find("day1") != std::string::npos ? 1 : 2;
		const FireWeatherPayload outlook = parse_fire_weather(body, day, FireWeatherLayer::Outlook);
		const FireWeatherPayload dry =
			parse_fire_weather(body, day, FireWeatherLayer::DryThunderstorm);

		ASSERT_EQ(outlook.features.size(), 3u) << name;
		// dn 10 has no dry-thunderstorm band, so that polygon is skipped.
		ASSERT_EQ(dry.features.size(), 2u) << name;
		EXPECT_EQ(outlook.features[0].label, "ELEV") << name;
		EXPECT_EQ(outlook.features[1].label, "CRIT") << name;
		EXPECT_EQ(outlook.features[2].label, "EXTM") << name;
		EXPECT_EQ(dry.features[0].label, "IDRT") << name;
		EXPECT_EQ(dry.features[1].label, "SDRT") << name;
		for (const FireWeatherFeature& f : dry.features) {
			EXPECT_EQ(f.layer, FireWeatherLayer::DryThunderstorm) << name;
			EXPECT_EQ(f.severity, 0) << name;
			EXPECT_NE(f.label, "ELEV") << name;
			EXPECT_NE(f.label, "CRIT") << name;
			EXPECT_NE(f.label, "EXTM") << name;
		}
	}
}

TEST(Models, FireWeatherDryThunderstormCodesUseTheirOwnLabels) {
	const std::string body = R"({"features":[
		{"attributes":{"dn":5},"geometry":{"rings":[[[0,1],[1,1],[1,0],[0,0],[0,1]]]}},
		{"attributes":{"dn":8},"geometry":{"rings":[[[2,1],[3,1],[3,0],[2,0],[2,1]]]}}
	]})";
	const FireWeatherPayload payload =
		parse_fire_weather(body, 1, FireWeatherLayer::DryThunderstorm);
	ASSERT_EQ(payload.features.size(), 2u);
	EXPECT_EQ(payload.features[0].label, "IDRT");
	EXPECT_EQ(payload.features[0].layer, FireWeatherLayer::DryThunderstorm);
	EXPECT_EQ(payload.features[0].severity, 0);
	EXPECT_EQ(payload.features[1].label, "SDRT");
	EXPECT_EQ(payload.features[1].layer, FireWeatherLayer::DryThunderstorm);
	EXPECT_EQ(payload.features[1].severity, 0);
}

TEST(Models, FireWeatherOmitsNoRiskSentinelPolygons) {
	const std::string body = R"({"features":[
		{"attributes":{"dn":0},"geometry":{"rings":[[[0,1],[1,1],[1,0],[0,0],[0,1]]]}},
		{"attributes":{"LABEL":"Probability Too Low"},"geometry":{"rings":[[[2,1],[3,1],[3,0],[2,0],[2,1]]]}},
		{"attributes":{"dn":5},"geometry":{"rings":[[[4,1],[5,1],[5,0],[4,0],[4,1]]]}}
	]})";

	const FireWeatherPayload payload =
		parse_fire_weather(body, 4, FireWeatherLayer::DryThunderstorm);

	ASSERT_EQ(payload.features.size(), 1u);
	EXPECT_TRUE(payload.features[0].label.empty());
	EXPECT_DOUBLE_EQ(payload.features[0].probability, 0.05);
	EXPECT_EQ(payload.features[0].severity, 0);

	// SPC's static files spell it DN, as in their {"DN":0,"LABEL":"No Areas"}.
	for (const char* fields : {R"({"DN":0,"LABEL":"No Areas"})", R"({"DN":"0","LABEL":"ELEV"})"}) {
		const std::string geojson = std::format(
			R"({{"features":[{{"properties":{},"geometry":{{"type":"Polygon","coordinates":[[[0,1],[1,1],[1,0],[0,0],[0,1]]]}}}}]}})",
			fields);
		EXPECT_TRUE(parse_fire_weather(geojson, 1, FireWeatherLayer::Outlook).features.empty())
			<< fields;
	}
}

TEST(Models, ExtendedFireWeatherNormalizesPublishedProbabilities) {
	const std::string body = R"({"features":[
		{"attributes":{"label":"0.40","dn":40},"geometry":{"rings":[[[0,1],[1,1],[1,0],[0,0],[0,1]]]}},
		{"attributes":{"dn":"15"},"geometry":{"rings":[[[2,1],[3,1],[3,0],[2,0],[2,1]]]}},
		{"attributes":{"dn":150},"geometry":{"rings":[[[4,1],[5,1],[5,0],[4,0],[4,1]]]}},
		{"attributes":{"dn":-5},"geometry":{"rings":[[[6,1],[7,1],[7,0],[6,0],[6,1]]]}}
	]})";

	const FireWeatherPayload payload =
		parse_fire_weather(body, 5, FireWeatherLayer::WindLowHumidity);

	ASSERT_EQ(payload.features.size(), 2u);
	EXPECT_EQ(payload.features[0].label, "0.40");
	EXPECT_DOUBLE_EQ(payload.features[0].probability, 0.40);
	EXPECT_EQ(payload.features[0].severity, 0);
	EXPECT_TRUE(payload.features[1].label.empty());
	EXPECT_DOUBLE_EQ(payload.features[1].probability, 0.15);
	EXPECT_EQ(payload.features[1].severity, 0);
}

TEST(Models, MesoscaleRawTextOnly) {
	const MesoscalePayload p =
		parse_mesoscale_discussions(read_fixture("arcgis_mesoscale_discussion.esri.json"));
	ASSERT_GT(p.discussions.size(), 0u);
	EXPECT_FALSE(p.discussions[0].name.empty());
	EXPECT_NE(p.discussions[0].url.find("spc.noaa.gov"), std::string::npos);
	EXPECT_FALSE(p.discussions[0].rings.empty());
}

TEST(Models, MesoscaleSkipsTheNoAreaPlaceholder) {
	// Captured live with no active discussion: one "NoArea" feature with a
	// tiny ring and null links.
	const std::string body = read_fixture("arcgis_mesoscale_discussion_noarea.esri.json");
	ASSERT_NE(body.find("NoArea"), std::string::npos);

	const MesoscalePayload p = parse_mesoscale_discussions(body);

	EXPECT_TRUE(p.discussions.empty());
}

TEST(Models, WatchParsesIemGeoJson) {
	const WatchPayload p = parse_watches(read_fixture("iem_spc_watch.json"));
	ASSERT_GT(p.watches.size(), 0u);
	EXPECT_EQ(p.watches[0].type, "TOR");
	EXPECT_EQ(p.watches[0].number, 139);
	EXPECT_EQ(p.watches[0].year, 2024);
	EXPECT_EQ(p.watches[0].issued_at, "2024-04-26T15:10:00Z");
	EXPECT_GT(p.watches[0].max_hail_size, 0.0);
	EXPECT_FALSE(p.watches[0].rings.empty());
}

TEST(Models, WatchReadsEsriAttributesLikeGeoJsonProperties) {
	// Every other feature parser accepts Esri `attributes` as well as GeoJSON
	// `properties`; watches must too, with either geometry shape.
	const char* const rings =
		R"("geometry":{"rings":[[[-98.27,32.02],[-94.29,34.12],[-94.29,32.38],[-98.27,30.28],[-98.27,32.02]]],"spatialReference":{"wkid":4326}})";
	const char* const multipolygon =
		R"("geometry":{"type":"MultiPolygon","coordinates":[[[[-98.27,32.02],[-94.29,34.12],[-94.29,32.38],[-98.27,30.28],[-98.27,32.02]]]]})";
	for (const char* key : {"properties", "attributes"}) {
		for (const char* geometry : {rings, multipolygon}) {
			const std::string body = std::string{R"({"features":[{")"} + key +
									 R"(":{"type":"TOR","number":139,"year":2024,"sel":"SEL9"},)" +
									 geometry + "}]}";
			const WatchPayload p = parse_watches(body);
			ASSERT_EQ(p.watches.size(), 1u) << key << " " << geometry;
			EXPECT_EQ(p.watches[0].number, 139) << key;
			EXPECT_EQ(p.watches[0].sel, "SEL9") << key;
			EXPECT_EQ(p.watches[0].rings.size(), 1u) << key << " " << geometry;
		}
	}
}

TEST(Models, ArcGisParsersReadEitherFeatureShape) {
	// Their headers promise Esri or GeoJSON; only the Esri form was exercised.
	const char* const rings =
		R"("geometry":{"rings":[[[-98.27,32.02],[-94.29,34.12],[-94.29,32.38],[-98.27,30.28],[-98.27,32.02]]],"spatialReference":{"wkid":4326}})";
	const char* const polygon =
		R"("geometry":{"type":"Polygon","coordinates":[[[-98.27,32.02],[-94.29,34.12],[-94.29,32.38],[-98.27,30.28],[-98.27,32.02]]]})";
	for (const char* key : {"properties", "attributes"}) {
		for (const char* geometry : {rings, polygon}) {
			const auto body = [&](std::string_view fields) {
				return std::string{R"({"features":[{")"} + key + R"(":)" + std::string{fields} +
					   "," + geometry + "}]}";
			};
			const ConditionalIntensityPayload ci =
				parse_conditional_intensity(body(R"({"LABEL":"CIG2"})"), 1, "tornado");
			ASSERT_EQ(ci.features.size(), 1u) << key << " " << geometry;
			EXPECT_EQ(ci.features[0].cig_level, 2) << key;
			EXPECT_EQ(ci.features[0].rings.size(), 1u) << key << " " << geometry;

			const FireWeatherPayload fire =
				parse_fire_weather(body(R"({"dn":8})"), 1, FireWeatherLayer::Outlook);
			ASSERT_EQ(fire.features.size(), 1u) << key << " " << geometry;
			EXPECT_EQ(fire.features[0].label, "CRIT") << key;
			EXPECT_EQ(fire.features[0].rings.size(), 1u) << key << " " << geometry;

			const MesoscalePayload md =
				parse_mesoscale_discussions(body(R"({"name":"MD 0746","folderpath":"x"})"));
			ASSERT_EQ(md.discussions.size(), 1u) << key << " " << geometry;
			EXPECT_EQ(md.discussions[0].name, "MD 0746") << key;
			EXPECT_EQ(md.discussions[0].rings.size(), 1u) << key << " " << geometry;
		}
	}
}

TEST(Models, GeometryUsesCoordinatesWhenRingsHoldsNone) {
	// A producer may emit both keys and null the unused one (#77), or leave it
	// holding no polygon: no ring, an unreadable one, a hole, or no area (#82).
	const std::string coordinates =
		R"("type":"Polygon","coordinates":[[[-98.27,32.02],[-94.29,34.12],[-94.29,32.38],[-98.27,30.28],[-98.27,32.02]]])";
	for (const char* rings :
		 {"null", "[]", R"("x")", "{}", "[null]", "[[]]", R"(["x"])", "[[null]]",
		  "[[[0,0],[1,0],[1,1],[0,0]]]", "[[[0,0],[0,0],[0,0],[0,0]]]"}) {
		const std::string geometry =
			R"("geometry":{"rings":)" + std::string{rings} + "," + coordinates + "}";
		const auto body = [&](std::string_view fields) {
			return R"({"features":[{"properties":)" + std::string{fields} + "," + geometry + "}]}";
		};
		const WatchPayload watches = parse_watches(body(R"({"type":"TOR","number":139})"));
		ASSERT_EQ(watches.watches.size(), 1u) << rings;
		EXPECT_EQ(watches.watches[0].rings.size(), 1u) << rings;

		const Day48OutlookPayload day4 = parse_day4_8(body(R"({"dn":15})"), 4);
		ASSERT_EQ(day4.features.size(), 1u) << rings;
		EXPECT_EQ(day4.features[0].rings.size(), 1u) << rings;

		const ConditionalIntensityPayload ci =
			parse_conditional_intensity(body(R"({"LABEL":"CIG2"})"), 1, "tornado");
		ASSERT_EQ(ci.features.size(), 1u) << rings;
		EXPECT_EQ(ci.features[0].rings.size(), 1u) << rings;

		const FireWeatherPayload fire =
			parse_fire_weather(body(R"({"dn":8})"), 1, FireWeatherLayer::Outlook);
		ASSERT_EQ(fire.features.size(), 1u) << rings;
		EXPECT_EQ(fire.features[0].rings.size(), 1u) << rings;

		const MesoscalePayload md = parse_mesoscale_discussions(body(R"({"name":"MD 0746"})"));
		ASSERT_EQ(md.discussions.size(), 1u) << rings;
		EXPECT_EQ(md.discussions[0].rings.size(), 1u) << rings;
	}

	// Esri rings that hold a polygon still win over coordinates.
	const WatchPayload both = parse_watches(
		R"({"features":[{"properties":{"number":1},"geometry":{"rings":[[[0,1],[1,1],[1,0],[0,0],[0,1]]],)" +
		coordinates + "}}]}");
	ASSERT_EQ(both.watches.size(), 1u);
	ASSERT_EQ(both.watches[0].rings.size(), 1u);
	EXPECT_EQ(both.watches[0].rings[0].front().lon, 0.0);
}

TEST(Models, FeatureFieldsFallBackToAttributesWhenPropertiesHoldNone) {
	// Same shape as #77: a null `properties` must not hide Esri `attributes`.
	const char* const geometry = R"("geometry":{"rings":[[[0,1],[1,1],[1,0],[0,0],[0,1]]]})";
	for (const char* properties : {"null", "[]", R"("x")"}) {
		const auto body = [&](std::string_view attributes) {
			return R"({"features":[{"properties":)" + std::string{properties} +
				   R"(,"attributes":)" + std::string{attributes} + "," + geometry + "}]}";
		};
		const WatchPayload watches = parse_watches(body(R"({"number":139})"));
		ASSERT_EQ(watches.watches.size(), 1u) << properties;
		EXPECT_EQ(watches.watches[0].number, 139) << properties;

		const Day48OutlookPayload day4 = parse_day4_8(body(R"({"dn":15})"), 4);
		ASSERT_EQ(day4.features.size(), 1u) << properties;
		EXPECT_DOUBLE_EQ(day4.features[0].probability, 0.15) << properties;

		const ConditionalIntensityPayload ci =
			parse_conditional_intensity(body(R"({"LABEL":"CIG2"})"), 1, "tornado");
		ASSERT_EQ(ci.features.size(), 1u) << properties;
		EXPECT_EQ(ci.features[0].cig_level, 2) << properties;

		const FireWeatherPayload fire =
			parse_fire_weather(body(R"({"dn":8})"), 1, FireWeatherLayer::Outlook);
		ASSERT_EQ(fire.features.size(), 1u) << properties;
		EXPECT_EQ(fire.features[0].label, "CRIT") << properties;

		const MesoscalePayload md = parse_mesoscale_discussions(body(R"({"name":"MD 0746"})"));
		ASSERT_EQ(md.discussions.size(), 1u) << properties;
	}
}

TEST(Models, AreasDroppedForTheirFieldsAreNotParsed) {
	// A dropped area's geometry must not fail the payload or spend its
	// projection budget.
	const char* const bad = R"({"rings":[[[0,1],null,[1,0],[0,0],[0,1]]]})";
	const char* const good = R"({"rings":[[[0,1],[1,1],[1,0],[0,0],[0,1]]]})";
	const auto body = [&](std::string_view dropped, std::string_view kept) {
		return std::format(
			R"({{"features":[{{"attributes":{},"geometry":{}}},{{"attributes":{},"geometry":{}}}]}})",
			dropped, bad, kept, good);
	};
	EXPECT_EQ(parse_day4_8(body(R"({"dn":0})", R"({"dn":15})"), 4).features.size(), 1u);
	EXPECT_EQ(
		parse_fire_weather(body(R"({"dn":150})", R"({"dn":15})"), 3, FireWeatherLayer::Outlook)
			.features.size(),
		1u);

	// Projected, each of these 300 dropped areas would add 3,799 points and
	// together overrun the one-million-point budget.
	const auto mercator = [](std::string_view dropped) {
		std::string features;
		for (int i = 0; i < 300; ++i) {
			features += std::format(
				R"({{"attributes":{},"geometry":{{"rings":[[[-19000000,-19000000],[-19000000,19000000],[19000000,19000000],[-19000000,-19000000]]]}}}},)",
				dropped);
		}
		features +=
			R"({"attributes":{"dn":15},"geometry":{"rings":[[[0,100000],[100000,100000],[100000,0],[0,0],[0,100000]]]}})";
		return std::format(R"({{"spatialReference":{{"wkid":3857}},"features":[{}]}})", features);
	};
	EXPECT_EQ(parse_day4_8(mercator(R"({"dn":0})"), 4).features.size(), 1u);
	EXPECT_EQ(
		parse_fire_weather(mercator(R"({"dn":150})"), 3, FireWeatherLayer::Outlook).features.size(),
		1u);
}

TEST(Models, EmptyGeometrySpatialReferenceDefersToTheCollection) {
	// `{}` names no reference, so the collection's Web Mercator applies: 100 km
	// east is about 0.898 degrees, not 100,000.
	for (const char* local : {"{}", R"({"wkid":null})", "null"}) {
		const std::string body = std::format(
			R"({{"spatialReference":{{"wkid":3857}},"features":[{{"attributes":{{"dn":15}},"geometry":{{"spatialReference":{},"rings":[[[0,100000],[100000,100000],[100000,0],[0,0],[0,100000]]]}}}}]}})",
			local);
		const Day48OutlookPayload p = parse_day4_8(body, 4);
		ASSERT_EQ(p.features.size(), 1u) << local;
		EXPECT_NEAR(p.features[0].rings[0][1].lon, 0.8983152841195214, 1e-9) << local;
	}
	// A collection's `{}` likewise names nothing, like no reference at all.
	const Day48OutlookPayload unreferenced = parse_day4_8(
		R"({"spatialReference":{},"features":[{"attributes":{"dn":15},"geometry":{"rings":[[[0,1],[1,1],[1,0],[0,0],[0,1]]]}}]})",
		4);
	ASSERT_EQ(unreferenced.features.size(), 1u);
	EXPECT_EQ(unreferenced.features[0].rings[0][1].lon, 1.0);
	// One that names something we can't read still fails.
	EXPECT_THROW(
		(void)parse_day4_8(
			R"({"spatialReference":{"wkid":4326},"features":[{"attributes":{"dn":15},"geometry":{"spatialReference":{"wkt":"PROJCS[]"},"rings":[[[0,1],[1,1],[1,0],[0,0],[0,1]]]}}]})",
			4),
		std::runtime_error);
}

TEST(Models, StaticProbabilityFilesSkipConditionalIntensityAreas) {
	// SPC's static tornado file also carries a CIG1 area (DN 2). Its DN is a
	// band code, not a 2% probability.
	const ProbOutlookPayload p =
		parse_probabilistic(read_fixture("day1otlk_torn.nolyr.geojson"), 1, "tornado");
	ASSERT_EQ(p.features.size(), 3u);
	EXPECT_DOUBLE_EQ(p.features[0].probability, 0.02);
	EXPECT_DOUBLE_EQ(p.features[1].probability, 0.05);
	EXPECT_DOUBLE_EQ(p.features[2].probability, 0.10);
}

TEST(Models, UpperCaseDnNamesABandThatHasNoLabel) {
	// Static SPC feeds spell it DN, as they spell LABEL, ISSUE, and VALID.
	const auto body = [](std::string_view fields) {
		return std::format(
			R"({{"features":[{{"properties":{},"geometry":{{"type":"Polygon","coordinates":[[[0,0],[1,0],[1,1],[0,1],[0,0]]]}}}}]}})",
			fields);
	};
	const CategoricalOutlookPayload cat = parse_categorical(body(R"({"DN":4})"), 1);
	ASSERT_EQ(cat.features.size(), 1u);
	EXPECT_EQ(cat.features[0].label, "SLGT");
	// A band named as a string, as with lower-case dn (#87).
	const CategoricalOutlookPayload named = parse_categorical(body(R"({"DN":"MDT"})"), 1);
	ASSERT_EQ(named.features.size(), 1u);
	EXPECT_EQ(named.features[0].label, "MDT");

	const FireWeatherPayload fire =
		parse_fire_weather(body(R"({"DN":8})"), 1, FireWeatherLayer::Outlook);
	ASSERT_EQ(fire.features.size(), 1u);
	EXPECT_EQ(fire.features[0].label, "CRIT");
}

TEST(Models, StormReportPropertyCoordinatesNeedBothHalves) {
	// Half a pair is not a location; (lon, 0) would be a made-up point.
	const StormReportPayload half =
		parse_storm_reports(R"({"features":[{"properties":{"lon":-97.5},"geometry":null}]})");
	ASSERT_EQ(half.reports.size(), 1u);
	EXPECT_EQ(half.reports[0].location.lon, 0.0);
	EXPECT_EQ(half.reports[0].location.lat, 0.0);

	const StormReportPayload both = parse_storm_reports(
		R"({"features":[{"properties":{"lon":-97.5,"lat":"35.25"},"geometry":null}]})");
	ASSERT_EQ(both.reports.size(), 1u);
	EXPECT_EQ(both.reports[0].location.lon, -97.5);
	EXPECT_EQ(both.reports[0].location.lat, 35.25);
}

TEST(Models, WatchNumbersThatAreNotFiniteIntegersBecomeZero) {
	// A plain cast of inf or 1e300 to int32 is undefined behavior.
	const WatchPayload p = parse_watches(R"({"features":[
		{"properties":{"number":"inf","year":1e300}},
		{"properties":{"number":"nan","year":-5e20}}
	]})");
	ASSERT_EQ(p.watches.size(), 2u);
	for (const Watch& w : p.watches) {
		EXPECT_EQ(w.number, 0);
		EXPECT_EQ(w.year, 0);
	}
}

TEST(Models, StormReportsReserveOnlyForReports) {
	// Values that aren't features become no reports, so they reserve nothing.
	std::string body = R"({"type":"FeatureCollection","features":[)";
	for (int i = 0; i < 10000; ++i) {
		body += i == 0 ? "0" : ",0";
	}
	body += "]}";
	const StormReportPayload p = parse_storm_reports(body);
	EXPECT_TRUE(p.reports.empty());
	EXPECT_EQ(p.reports.capacity(), std::vector<StormReport>{}.capacity());
}

TEST(Models, StormReportsParseIemLsr) {
	const StormReportPayload p = parse_storm_reports(read_fixture("iem_storm_reports.json"));
	ASSERT_GT(p.reports.size(), 0u);
	std::vector<StormReport> sized_once;
	sized_once.reserve(p.reports.size());
	EXPECT_EQ(p.reports.capacity(), sized_once.capacity()); // one reservation, no growth
	for (std::size_t i = 0; i < 5 && i < p.reports.size(); ++i) {
		const StormReport& sr = p.reports[i];
		EXPECT_FALSE(sr.type_text.empty());
		EXPECT_NE(sr.location.lon, 0.0);
		EXPECT_NE(sr.location.lat, 0.0);
		EXPECT_EQ(sr.wfo.size(), 3u);
	}
}

TEST(JsonHelpers, ToInt32RejectsValuesACastCouldNotRepresent) {
	EXPECT_EQ(detail::to_int32(139.0), 139);
	EXPECT_EQ(detail::to_int32(-7.9), -7);
	EXPECT_EQ(detail::to_int32(std::numeric_limits<double>::infinity()), std::nullopt);
	EXPECT_EQ(detail::to_int32(std::numeric_limits<double>::quiet_NaN()), std::nullopt);
	EXPECT_EQ(detail::to_int32(3e9), std::nullopt);
	EXPECT_EQ(detail::to_int32(-3e9), std::nullopt);
}

TEST(EsriRings, OrientationHelper) {
	// CCW unit square -> positive signed area; CW -> negative.
	const Polygon ccw = {{0, 0}, {1, 0}, {1, 1}, {0, 1}, {0, 0}};
	const Polygon cw = {{0, 0}, {0, 1}, {1, 1}, {1, 0}, {0, 0}};
	EXPECT_GT(detail::ring_signed_area(ccw), 0.0);
	EXPECT_LT(detail::ring_signed_area(cw), 0.0);
}

TEST(Models, EsriWebMercatorFireWeatherUsesGeographicCoordinates) {
	const FireWeatherPayload payload = parse_fire_weather(
		read_fixture("arcgis_day1_fire_weather.esri.json"), 1, FireWeatherLayer::Outlook);
	ASSERT_FALSE(payload.features.empty());
	ASSERT_FALSE(payload.features.front().rings.empty());
	ASSERT_FALSE(payload.features.front().rings.front().empty());
	// Independently projected by ArcGIS GeometryServer from the captured point.
	const LonLat first = payload.features.front().rings.front().front();
	EXPECT_NEAR(first.lon, -111.28000000022023, 1e-8);
	EXPECT_NEAR(first.lat, 34.380000000120639, 1e-8);
	for (const FireWeatherFeature& feature : payload.features) {
		for (const Polygon& ring : feature.rings) {
			for (const LonLat point : ring) {
				EXPECT_LE(std::abs(point.lon), 180.0);
				EXPECT_LE(std::abs(point.lat), 90.0);
			}
		}
	}
}

TEST(Models, UnsupportedEsriSpatialReferencesFailInsteadOfReturningMetersAsDegrees) {
	EXPECT_THROW(
		(void)parse_fire_weather(
			R"({"spatialReference":{"wkid":32612},"features":[{"attributes":{"dn":5},"geometry":{"rings":[[[0,0],[0,1],[1,1],[1,0],[0,0]]]}}]})",
			1, FireWeatherLayer::Outlook),
		std::runtime_error);
}

TEST(EsriRings, SpatialReferencesPreserveDegreesAndNormalizeMercatorAliases) {
	const Json geometry = *detail::parse_root(R"({"rings":[[[0,0],[0,1],[1,1],[1,0],[0,0]]]})");
	for (const int wkid : {4326, 4269}) {
		const Json reference = *detail::parse_root(std::format(R"({{"wkid":{}}})", wkid));
		const std::vector<Polygon> rings = detail::parse_esri_rings(geometry, &reference);
		ASSERT_EQ(rings.size(), 1u);
		EXPECT_EQ(rings[0][2].lon, 1.0);
		EXPECT_EQ(rings[0][2].lat, 1.0);
	}
	EXPECT_EQ(detail::parse_esri_rings(geometry)[0][2].lat, 1.0);
	for (const int wkid : {3857, 102100, 102113}) {
		const Json reference = *detail::parse_root(std::format(R"({{"wkid":{}}})", wkid));
		const std::vector<Polygon> rings = detail::parse_esri_rings(geometry, &reference);
		ASSERT_EQ(rings.size(), 1u);
		EXPECT_NEAR(rings[0][2].lon, 0.000008983152841195214, 1e-12);
		EXPECT_NEAR(rings[0][2].lat, 0.000008983152841195177, 1e-12);
	}
}

TEST(EsriRings, SpatialReferenceIdsMayBeNumericStrings) {
	// Like every other numeric field SPC and NOAA publish (#83).
	const Json geometry = *detail::parse_root(R"({"rings":[[[0,0],[0,1],[1,1],[1,0],[0,0]]]})");
	for (const char* degrees : {R"({"wkid":"4326"})", R"({"latestWkid":"4269","wkid":3857})"}) {
		const Json reference = *detail::parse_root(degrees);
		const std::vector<Polygon> rings = detail::parse_esri_rings(geometry, &reference);
		ASSERT_EQ(rings.size(), 1u) << degrees;
		EXPECT_EQ(rings[0][2].lon, 1.0) << degrees;
	}
	for (const char* mercator : {R"({"wkid":"3857"})", R"({"latestWkid":"102100","wkid":4326})"}) {
		const Json reference = *detail::parse_root(mercator);
		const std::vector<Polygon> rings = detail::parse_esri_rings(geometry, &reference);
		ASSERT_EQ(rings.size(), 1u) << mercator;
		EXPECT_NEAR(rings[0][2].lon, 0.000008983152841195214, 1e-12) << mercator;
	}
	for (const char* unsupported : {R"({"wkid":"9999"})", R"({"wkid":"4326x"})"}) {
		const Json reference = *detail::parse_root(unsupported);
		EXPECT_THROW((void)detail::parse_esri_rings(geometry, &reference), std::runtime_error)
			<< unsupported;
	}
}

TEST(EsriRings, GeometryReferenceOverridesCollectionAndLatestWkidOverridesLegacy) {
	const Json geometry = *detail::parse_root(
		R"({"spatialReference":{"wkid":32612,"latestWkid":4326},"rings":[[[0,0],[0,1],[1,1],[1,0],[0,0]]]})");
	const Json reference = *detail::parse_root(R"({"wkid":3857})");
	const std::vector<Polygon> rings = detail::parse_esri_rings(geometry, &reference);
	ASSERT_EQ(rings.size(), 1u);
	EXPECT_EQ(rings[0][2].lon, 1.0);
	EXPECT_EQ(rings[0][2].lat, 1.0);
}

TEST(EsriRings, InvalidProjectedLongitudeFailsRatherThanWrapping) {
	const Json geometry = *detail::parse_root(
		R"({"spatialReference":{"wkid":3857},"rings":[[[30000000,0],[30000000,1],[30000001,1],[30000001,0],[30000000,0]]]})");
	EXPECT_THROW((void)detail::parse_esri_rings(geometry), std::runtime_error);
}

TEST(EsriRings, InvalidProjectedLatitudeFailsRatherThanCollapsingToAPole) {
	for (const double latitude : {-1e20, 1e20}) {
		const Json geometry = *detail::parse_root(std::format(
			R"({{"spatialReference":{{"wkid":3857}},"rings":[[[0,{0}],[0,{1}],[1,{1}],[1,{0}],[0,{0}]]]}})",
			latitude, latitude + 1e10));
		EXPECT_THROW((void)detail::parse_esri_rings(geometry), std::runtime_error);
	}
}

TEST(Models, InvalidProjectedHolesFailBeforeBeingDiscarded) {
	EXPECT_THROW(
		(void)parse_fire_weather(
			R"({"spatialReference":{"wkid":3857},"features":[{"attributes":{"dn":5},"geometry":{"rings":[[[0,0],[0,1],[1,1],[30000000,100000000],[0,0]]]}}]})",
			1, FireWeatherLayer::Outlook),
		std::runtime_error);
}

TEST(EsriRings, AMalformedPointDropsItsRingForEverySupportedReference) {
	// Skipping the point would describe a different polygon, so the ring goes,
	// as it does in GeoJSON (#86). The geometry's other rings are kept.
	for (const int wkid : {3857, 102100, 102113, 4326, 4269}) {
		for (const char* point :
			 {"[2,1]", "null", "0", "[2]", "[\"bad\",1]", "[2,\"bad\"]", "[true,1]"}) {
			const Json geometry = *detail::parse_root(std::format(
				R"({{"spatialReference":{{"wkid":{}}},"rings":[[[0,0],[0,1],[1,1],[1,0],[0,0]],[[2,0],{},[3,1],[3,0],[2,0]]]}})",
				wkid, point));
			const std::size_t expected = std::string_view{point} == "[2,1]" ? 2 : 1;
			EXPECT_EQ(detail::parse_esri_rings(geometry).size(), expected)
				<< "wkid=" << wkid << " point=" << point;
		}
	}
	const Json no_reference = *detail::parse_root(R"({"rings":[[[0,0],null,[1,1],[1,0],[0,0]]]})");
	EXPECT_TRUE(detail::parse_esri_rings(no_reference).empty());
}

TEST(Models, AMalformedEsriPointCostsOnlyItsOwnArea) {
	// One bad point used to fail the whole payload, while the same features as
	// GeoJSON kept every good area (#86). 1e999 reads as null (#74).
	const std::string fields = R"({"dn":15,"LABEL":"15","number":1,"name":"MD 1"})";
	const std::string good = "[[0,1],[1,1],[1,0],[0,0],[0,1]]";
	for (const char* bad :
		 {R"([["x",1],[1,1],[1,0],[0,0],["x",1]])", "[[1e999,1],[1,1],[1,0],[0,0],[0,1]]"}) {
		const std::string esri = std::format(
			R"({{"features":[{{"attributes":{0},"geometry":{{"rings":[{1}]}}}},{{"attributes":{0},"geometry":{{"rings":[{2}]}}}}]}})",
			fields, bad, good);
		const std::string geojson = std::format(
			R"({{"features":[{{"properties":{0},"geometry":{{"type":"Polygon","coordinates":[{1}]}}}},{{"properties":{0},"geometry":{{"type":"Polygon","coordinates":[{2}]}}}}]}})",
			fields, bad, good);
		for (const std::string& body : {esri, geojson}) {
			EXPECT_EQ(parse_probabilistic(body, 1, "tornado").features.size(), 1u) << body;
			EXPECT_EQ(parse_day4_8(body, 4).features.size(), 1u) << body;
			EXPECT_EQ(parse_fire_weather(body, 3, FireWeatherLayer::Outlook).features.size(), 1u)
				<< body;
			EXPECT_EQ(parse_conditional_intensity(body, 1, "tornado").features.size(), 1u) << body;
			const WatchPayload watches = parse_watches(body);
			ASSERT_EQ(watches.watches.size(), 2u) << body;
			EXPECT_TRUE(watches.watches[0].rings.empty()) << body;
			EXPECT_EQ(watches.watches[1].rings.size(), 1u) << body;
		}
	}
}

TEST(EsriRings, ExtraCoordinateDimensionsRemainSupported) {
	const Json geometry = *detail::parse_root(
		R"({"rings":[[[0,0,5,null],[0,1,6,null],[1,1,7,null],[1,0,8,null],[0,0,5,null]]]})");
	const std::vector<Polygon> rings = detail::parse_esri_rings(geometry);
	ASSERT_EQ(rings.size(), 1u);
	ASSERT_EQ(rings[0].size(), 5u);
	EXPECT_DOUBLE_EQ(rings[0][2].lon, 1.0);
	EXPECT_DOUBLE_EQ(rings[0][2].lat, 1.0);
}

TEST(EsriRings, ProjectedEdgesPreserveMembershipIncludingImplicitClosingEdge) {
	// In the source plane the triangle's diagonal is y = bottom + x * slope.
	// Probe 20 projected metres to either side, using the independent sinh
	// inverse formula to express those probes in geographic coordinates.
	constexpr double kRadius = 6378137.0;
	constexpr double kDegrees = 180.0 / std::numbers::pi;
	for (const double bottom : {0.0, -10000000.0}) {
		for (const bool closed : {false, true}) {
			const std::string closing = closed ? std::format(",[0,{}]", bottom) : "";
			const Json geometry = *detail::parse_root(std::format(
				R"({{"spatialReference":{{"wkid":3857}},"rings":[[[0,{}],[0,10000000],[10000000,10000000]{}]]}})",
				bottom, closing));
			const std::vector<Polygon> rings = detail::parse_esri_rings(geometry);
			ASSERT_EQ(rings.size(), 1u);
			for (std::size_t i = 0; i < rings[0].size(); ++i) {
				const LonLat a = rings[0][i];
				const LonLat b = rings[0][(i + 1) % rings[0].size()];
				if (a.lon == b.lon || a.lat == b.lat) {
					continue;
				}
				for (const double t : {0.25, 0.5, 0.75}) {
					const double x = std::lerp(a.lon, b.lon, t) / kDegrees * kRadius;
					const double y = bottom + x * (10000000.0 - bottom) / 10000000.0;
					const double expected = std::atan(std::sinh(y / kRadius));
					const double actual = std::lerp(a.lat, b.lat, t) / kDegrees;
					EXPECT_LE(std::abs(actual - expected) * kRadius, 1.0);
				}
			}
			for (const double x : {1000000.0, 3000000.0, 7000000.0, 9000000.0}) {
				for (const double offset : {-20.0, 20.0}) {
					const double y = bottom + x * (10000000.0 - bottom) / 10000000.0 + offset;
					const double lon = x / kRadius * kDegrees;
					const double lat = std::atan(std::sinh(y / kRadius)) * kDegrees;
					EXPECT_EQ(point_in_polygon(lon, lat, rings[0]), offset > 0.0)
						<< "bottom=" << bottom << " closed=" << closed << " x=" << x
						<< " offset=" << offset;
				}
			}
			if (closed) {
				EXPECT_DOUBLE_EQ(rings[0].front().lon, rings[0].back().lon);
				EXPECT_DOUBLE_EQ(rings[0].front().lat, rings[0].back().lat);
			}
		}
	}
}

TEST(EsriRings, ProjectedExpansionBudgetFailsInsteadOfReturningInaccurateEdges) {
	std::string points;
	for (int i = 0; i < 300; ++i) {
		points += "[-19000000,-19000000],[-19000000,19000000],[19000000,19000000],";
	}
	points += "[-19000000,-19000000]";
	const Json geometry = *detail::parse_root(
		std::format(R"({{"spatialReference":{{"wkid":3857}},"rings":[[{}]]}})", points));
	EXPECT_THROW((void)detail::parse_esri_rings(geometry), std::runtime_error);
}

TEST(EsriRings, ProjectedExpansionBudgetAppliesAcrossAllRings) {
	std::string rings;
	for (int i = 0; i < 300; ++i) {
		if (i != 0) {
			rings += ',';
		}
		rings += "[[-19000000,-19000000],[-19000000,19000000],[19000000,19000000],[-19000000,-"
				 "19000000]]";
	}
	const Json geometry = *detail::parse_root(
		std::format(R"({{"spatialReference":{{"wkid":3857}},"rings":[{}]}})", rings));
	EXPECT_THROW((void)detail::parse_esri_rings(geometry), std::runtime_error);
}

std::string projected_feature_payload(std::size_t count) {
	std::string features;
	for (std::size_t i = 0; i < count; ++i) {
		if (i != 0) {
			features += ',';
		}
		features +=
			R"({"properties":{"dn":15,"LABEL":"15","name":"Risk","number":1},"geometry":{"rings":[[[-19000000,-19000000],[-19000000,19000000],[19000000,19000000],[-19000000,-19000000]]]}})";
	}
	return std::format(R"({{"spatialReference":{{"wkid":3857}},"features":[{}]}})", features);
}

TEST(Models, ProjectionExpansionBudgetSpansEveryFeatureInThePayload) {
	const std::string body = projected_feature_payload(300);
	EXPECT_THROW((void)parse_fire_weather(body, 1, FireWeatherLayer::Outlook), std::runtime_error);
	EXPECT_THROW((void)parse_day4_8(body, 4), std::runtime_error);
	EXPECT_THROW((void)parse_conditional_intensity(body, 1, "tornado"), std::runtime_error);
	EXPECT_THROW((void)parse_mesoscale_discussions(body), std::runtime_error);
	EXPECT_THROW((void)parse_watches(body), std::runtime_error);
}

TEST(Models, ProjectionBudgetsAreIndependentForSequentialAndConcurrentPayloads) {
	const std::string body = projected_feature_payload(200);
	auto parse_count = [&body] {
		return parse_fire_weather(body, 1, FireWeatherLayer::Outlook).features.size();
	};
	std::future<std::size_t> first = std::async(std::launch::async, parse_count);
	std::future<std::size_t> second = std::async(std::launch::async, parse_count);
	EXPECT_EQ(first.get(), 200u);
	EXPECT_EQ(second.get(), 200u);
	EXPECT_EQ(parse_count(), 200u);
	EXPECT_EQ(parse_count(), 200u);
}

TEST(Models, GeometryReferenceOverridesDoNotLeakBetweenFeatures) {
	const FireWeatherPayload payload = parse_fire_weather(
		R"({"spatialReference":{"wkid":3857},"features":[{"properties":{"dn":5},"geometry":{"spatialReference":{"wkid":4326},"rings":[[[0,0],[0,1],[1,1],[1,0],[0,0]]]}},{"properties":{"dn":5},"geometry":{"rings":[[[0,0],[0,1],[1,1],[1,0],[0,0]]]}}]})",
		1, FireWeatherLayer::Outlook);
	ASSERT_EQ(payload.features.size(), 2u);
	ASSERT_EQ(payload.features[0].rings.size(), 1u);
	ASSERT_EQ(payload.features[1].rings.size(), 1u);
	EXPECT_DOUBLE_EQ(payload.features[0].rings[0][2].lat, 1.0);
	EXPECT_NEAR(payload.features[1].rings[0][2].lat, 0.000008983152841195177, 1e-12);
}

TEST(ArcGISParity, CapturedMercatorFireWeatherKeepsProjectedPlaneMembership) {
	constexpr double kRadius = 6378137.0;
	constexpr double kDegrees = 180.0 / std::numbers::pi;
	std::size_t probes = 0;
	for (const char* fixture :
		 {"arcgis_day1_fire_weather.esri.json", "arcgis_day2_fire_weather.esri.json"}) {
		const Json root = *detail::parse_root(read_fixture(fixture));
		for (const Json& feature : detail::lookup(root, "features")->get_array()) {
			const Json& geometry = *detail::lookup(feature, "geometry");
			const std::vector<Polygon> geographic =
				detail::parse_esri_rings(geometry, detail::lookup(root, "spatialReference"));
			std::size_t outer = 0;
			for (const Json& raw_ring : detail::lookup(geometry, "rings")->get_array()) {
				Polygon projected;
				for (const Json& point : raw_ring.get_array()) {
					projected.push_back(
						{point.get_array()[0].get<double>(), point.get_array()[1].get<double>()});
				}
				if (detail::ring_signed_area(projected) > 0.0) {
					continue;
				}
				ASSERT_LT(outer, geographic.size());
				const std::vector<Polygon> projected_rings{projected};
				for (std::size_t i = 1; i < projected.size(); ++i) {
					const LonLat a = projected[i - 1];
					const LonLat b = projected[i];
					const double length = std::hypot(b.lon - a.lon, b.lat - a.lat);
					if (length == 0.0) {
						continue;
					}
					for (const double offset : {-20.0, 20.0}) {
						const double x = (a.lon + b.lon) / 2.0 - (b.lat - a.lat) / length * offset;
						const double y = (a.lat + b.lat) / 2.0 + (b.lon - a.lon) / length * offset;
						if (dist_to_boundary(x, y, projected_rings) < 2.0) {
							continue;
						}
						const double lon = x / kRadius * kDegrees;
						const double lat = std::atan(std::sinh(y / kRadius)) * kDegrees;
						EXPECT_EQ(point_in_polygon(lon, lat, geographic[outer]),
								  point_in_polygon(x, y, projected))
							<< fixture << " edge=" << i << " offset=" << offset;
						++probes;
					}
				}
				++outer;
			}
			EXPECT_EQ(outer, geographic.size());
		}
	}
	EXPECT_GT(probes, 100u);
}

} // namespace
