#include "spc/api.hpp"
#include "support/fixtures.hpp"
#include "support/transports.hpp"

#include <chrono>
#include <gtest/gtest.h>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace spc;
using Labels = std::vector<std::string_view>;

TEST(CategoricalMap, ExcludesInteriorRingsAndChecksTheExactUtcWindow) {
	using namespace std::chrono;
	const Result<CategoricalMap> map =
		parse_categorical_map(test::read_fixture("day1otlk_cat.nolyr.geojson"));
	ASSERT_TRUE(map) << map.error().message;
	EXPECT_FALSE(map->empty());
	EXPECT_EQ(map->labels_at({-99.75, 36.25}), Labels{"SLGT"});
	EXPECT_EQ(map->labels_at({-124, 25}), Labels{});
	const sys_seconds start = sys_days{May / 17 / 2026} + 12h;
	EXPECT_EQ(map->validity_at(start - 1s), OutlookValidity::Upcoming);
	EXPECT_EQ(map->validity_at(start), OutlookValidity::InEffect);
	EXPECT_EQ(map->validity_at(start + 24h), OutlookValidity::Expired);
}

TEST(CategoricalMap, EmptyIsNotMalformedAndInvalidPointsAreNotMisses) {
	const Result<CategoricalMap> map =
		parse_categorical_map(R"({"type":"FeatureCollection","features":[]})");
	ASSERT_TRUE(map);
	EXPECT_TRUE(map->empty());
	EXPECT_EQ(map->validity_at({}), OutlookValidity::Unknown);
	EXPECT_EQ(map->labels_at({0, 0}), Labels{});
	for (const LonLat point :
		 {LonLat{181, 0}, LonLat{0, -91}, LonLat{std::numeric_limits<double>::quiet_NaN(), 0}}) {
		const Result<Labels> labels = map->labels_at(point);
		ASSERT_FALSE(labels);
		EXPECT_EQ(labels.error().code, ErrorCode::InvalidRequest);
	}
	for (
		const std::string_view body :
		{"{", "{}", R"({"type":"FeatureCollection","features":[{}]})",
		 R"({"type":"FeatureCollection","properties":{"exceededTransferLimit":true},"features":[]})"}) {
		const Result<CategoricalMap> invalid = parse_categorical_map(body);
		ASSERT_FALSE(invalid);
		EXPECT_EQ(invalid.error().code, ErrorCode::ParseError);
	}
}

// From the Day 3 static feed issued 2026-12-16 19:02 UTC.
constexpr std::string_view kNoThunderstorms =
	R"({"type":"Feature","geometry":{"type":"GeometryCollection","geometries":[]},
	"properties":{"DN":0,"VALID":"202612181200","EXPIRE":"202612191200","ISSUE":"202612161902",
	"LABEL":"No Thunderstorms Forecast","LABEL2":""}})";

std::string collection(std::string_view features) {
	return std::string{R"({"type":"FeatureCollection","features":[)"} + std::string{features} +
		   "]}";
}

TEST(CategoricalMap, NoThunderstormsIsADatedEmptyMap) {
	using namespace std::chrono;
	const std::string body = collection(kNoThunderstorms);
	const Result<CategoricalMap> map = parse_categorical_map(body);
	ASSERT_TRUE(map) << map.error().message;
	EXPECT_TRUE(map->empty());
	EXPECT_EQ(map->labels_at({-97.34, 37.69}), Labels{});
	EXPECT_EQ(map->issued_at(), sys_days{December / 16 / 2026} + 19h + 2min);
	EXPECT_EQ(map->validity_at(sys_days{December / 18 / 2026} + 12h), OutlookValidity::InEffect);
	EXPECT_TRUE(parse_categorical(body, 3).features.empty());
	const auto with = [](std::string_view from, std::string_view to) {
		std::string feature{kNoThunderstorms};
		return feature.replace(feature.find(from), from.size(), to);
	};
	EXPECT_TRUE(parse_categorical_map(collection(with("\"DN\":0", "\"DN\":\"0\""))));
	EXPECT_TRUE(parse_categorical_map(collection(with("\"No Thunderstorms Forecast\"", "\"\""))));
	// Only a lone DN 0 feature without geometry or a risk label is the placeholder.
	for (const std::string& features :
		 {with("\"DN\":0", "\"DN\":3"), with("\"No Thunderstorms Forecast\"", "\"SLGT\""),
		  with("\"No Thunderstorms Forecast\"", "\"HIGH\""),
		  with("GeometryCollection", "MultiPolygon"),
		  with("[]", R"([{"type":"Point","coordinates":[0,0]}])"),
		  std::string{kNoThunderstorms} + ',' + std::string{kNoThunderstorms}}) {
		const Result<CategoricalMap> invalid = parse_categorical_map(collection(features));
		ASSERT_FALSE(invalid) << features;
		EXPECT_EQ(invalid.error().code, ErrorCode::ParseError);
	}
	// Nor can it start a longer ArcGIS result.
	const std::string truncated = R"({"exceededTransferLimit":true,)" + body.substr(1);
	const Result<CategoricalMap> paged =
		ArcGISClient(std::make_shared<test::FixedTransport>(truncated)).query_categorical_map(3);
	ASSERT_FALSE(paged);
	EXPECT_EQ(paged.error().code, ErrorCode::ParseError);
}

TEST(CategoricalMap, BothFeedsExcludeHolesAndPropagateFeedErrors) {
	const std::string body = test::read_fixture("arcgis_day2_categorical.geojson");
	const Result<CategoricalMap> day2 =
		ArcGISClient(std::make_shared<test::FixedTransport>(body)).query_categorical_map(2);
	ASSERT_TRUE(day2) << day2.error().message;
	EXPECT_EQ(day2->labels_at({-97.34, 37.69}), Labels{"ENH"});
	const std::shared_ptr<test::RecordingTransport> transport =
		std::make_shared<test::RecordingTransport>();
	transport->responses = {{200, test::read_fixture("day1otlk_cat.nolyr.geojson"), {}},
							{404, "", {}}};
	const StaticFeedClient client(transport);
	EXPECT_FALSE(client.day_categorical_map(0));
	const Result<CategoricalMap> day1 = client.day_categorical_map(1);
	ASSERT_TRUE(day1);
	EXPECT_EQ(day1->labels_at({-99.75, 36.25}), Labels{"SLGT"});
	const Result<CategoricalMap> missing = client.day_categorical_map(1);
	ASSERT_FALSE(missing);
	EXPECT_TRUE(missing.error().is_feed_unavailable());
}

TEST(CategoricalMap, PagesCombineInRiskOrderButNeverMixIssues) {
	const std::string first =
		R"({"type":"FeatureCollection","exceededTransferLimit":true,"features":[
		{"type":"Feature","properties":{"dn":3,"issue":"202605170000"},
		"geometry":{"type":"Polygon","coordinates":[[[0,0],[4,0],[4,4],[0,4],[0,0]]]}}]})";
	const std::string last = R"({"type":"FeatureCollection","features":[
		{"type":"Feature","properties":{"DN":"2","ISSUE":"202605170000"},
		"geometry":{"type":"MultiPolygon","coordinates":[[[[0,0],[4,0],[4,4],[0,4],[0,0]],
		[[1,1],[3,1],[3,3],[1,3],[1,1]]],[[[1.5,1.5],[2,1.5],[2,2],[1.5,2],[1.5,1.5]]]]}}]})";
	const std::shared_ptr<test::RecordingTransport> transport =
		std::make_shared<test::RecordingTransport>();
	transport->responses = {{200, first, {}}, {200, last, {}}};
	const ArcGISClient client(transport);
	EXPECT_FALSE(client.query_categorical_map(4));
	const Result<CategoricalMap> map = client.query_categorical_map(2);
	ASSERT_TRUE(map) << map.error().message;
	ASSERT_EQ(transport->requests.size(), 2U);
	EXPECT_NE(transport->requests.back().find("resultOffset=1"), std::string::npos);
	EXPECT_EQ(map->labels_at({1.25, 1.25}), Labels{"MRGL"});
	EXPECT_EQ(map->labels_at({1.75, 1.75}), (Labels{"TSTM", "MRGL"}));
	std::string updated = last;
	updated.replace(updated.find("20260517"), 8, "20260518");
	transport->responses.push_back({200, first, {}});
	transport->responses.push_back({200, updated, {}});
	const Result<CategoricalMap> mixed = client.query_categorical_map(2);
	ASSERT_FALSE(mixed);
	EXPECT_EQ(mixed.error().code, ErrorCode::ParseError);
	for (const std::string_view field : {"20260517", "[3,3]", "MultiPolygon"}) {
		std::string malformed = last;
		malformed.replace(malformed.find(field), field.size(),
						  field == "[3,3]" ? "null" : "invalid");
		EXPECT_FALSE(parse_categorical_map(malformed)) << field;
	}
}

} // namespace
