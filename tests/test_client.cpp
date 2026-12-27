/// @file test_client.cpp
/// @brief Client routing, paging, limits, and error mapping, through in-memory
/// transports. No network access.

#include "api/call_budget.hpp"
#include "models/from_tree.hpp"
#include "models/json.hpp"
#include "spc/api.hpp"
#include "spc/pagination.hpp"
#include "spc/retry.hpp"
#include "spc/version.hpp"
#include "support/fixtures.hpp"
#include "support/payload_text.hpp"
#include "support/transports.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <functional>
#include <future>
#include <gtest/gtest.h>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace spc;
using test::FixedTransport;
using test::read_fixture;
using test::RecordingTransport;

HttpResponse empty_feature_collection() {
	return {200, R"({"type":"FeatureCollection","features":[],"exceededTransferLimit":false})", {}};
}

/// `count` placeholder features plus the truncation flag, as ArcGIS returns
/// when a layer's maxRecordCount is below the requested page size.
std::string truncated_page(std::int32_t count) {
	std::string body = R"({"type":"FeatureCollection","features":[)";
	for (std::int32_t i = 0; i < count; ++i) {
		if (i > 0) {
			body += ",";
		}
		body += R"({"type":"Feature","properties":{},"geometry":null})";
	}
	body += R"(],"exceededTransferLimit":true})";
	return body;
}

/// Answers every request with a page padded to about `page_bytes`, truncated
/// or final, and counts what it served. Pages are built on demand so the
/// transport holds none of them.
class PaddedPagesTransport final : public HttpTransport {
public:
	PaddedPagesTransport(std::size_t page_bytes, bool truncated)
		: page_bytes_(page_bytes), truncated_(truncated) {}

	mutable std::int32_t calls = 0;
	mutable std::size_t bytes_served = 0;

	[[nodiscard]] Result<HttpResponse> get(std::string_view /*path*/) const override {
		HttpResponse response{200, {}, {}};
		response.body.reserve(page_bytes_ + 160);
		response.body += R"({"type":"FeatureCollection","features":[)"
						 R"({"type":"Feature","properties":{},"geometry":null}],"pad":")";
		response.body.append(page_bytes_, 'x');
		response.body += std::format(R"(","exceededTransferLimit":{}}})", truncated_);
		++calls;
		bytes_served += response.body.size();
		return response;
	}

private:
	std::size_t page_bytes_;
	bool truncated_;
};

/// Fails every request the way an allocation failure inside a call does.
class OutOfMemoryTransport final : public HttpTransport {
public:
	[[nodiscard]] Result<HttpResponse> get(std::string_view /*path*/) const override {
		throw std::bad_alloc{};
	}
};

/// Serves one truncated page, then throws something that is not a
/// std::exception, as a custom transport might.
class ThrowsAfterAPageTransport final : public HttpTransport {
public:
	mutable std::int32_t calls = 0;

	[[nodiscard]] Result<HttpResponse> get(std::string_view /*path*/) const override {
		if (calls++ == 0) {
			return HttpResponse{200, truncated_page(1), {}};
		}
		throw 42;
	}
};

/// The code `call` failed with, `Ok` if it succeeded, or a test failure if it
/// threw.
template <typename Call>
ErrorCode outcome_of(const Call& call) {
	try {
		const std::invoke_result_t<const Call&> result = call();
		return result ? ErrorCode::Ok : result.error().code;
	} catch (const std::exception& e) {
		ADD_FAILURE() << "client call threw " << e.what();
	} catch (...) {
		ADD_FAILURE() << "client call threw a non-std exception";
	}
	return ErrorCode::Unknown;
}

/// An Esri page of `count` Web Mercator features. Each ring has one diagonal
/// edge that projection subdivides into 3,800 steps, so a feature costs 3,799
/// of the one million added points a payload may hold.
std::string mercator_page(std::size_t count, bool truncated, std::string_view label = "15") {
	std::string features;
	for (std::size_t i = 0; i < count; ++i) {
		if (i != 0) {
			features += ',';
		}
		features += R"({"attributes":{"dn":15,"LABEL":")";
		features += label;
		features +=
			R"(","name":"Risk"},"geometry":{"rings":[[[-19000000,-19000000],[-19000000,19000000],[19000000,19000000],[-19000000,-19000000]]]}})";
	}
	return std::format(
		R"({{"spatialReference":{{"wkid":3857}},"features":[{}],"exceededTransferLimit":{}}})",
		features, truncated);
}

std::string arcgis_error_body(std::int32_t code) {
	return std::format(R"({{"error":{{"code":{},"message":"Busy","details":[]}}}})", code);
}

TEST(ClientRouting, StaticFeedAndArchiveRequestThePublishedUrls) {
	// IEM values are percent-encoded: an ISO offset's '+' would decode as a
	// space and a raw '&' would inject a parameter. IEM ignores `wfo=` on
	// lsr.geojson and returns every office; `wfos=` filters.
	const std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	transport->responses.assign(8, empty_feature_collection());
	const StaticFeedClient feeds{transport};
	const ArchiveClient archive{transport};

	ASSERT_TRUE(feeds.day_categorical(2));
	ASSERT_TRUE(feeds.day_probabilistic(1, "tornado"));
	ASSERT_TRUE(feeds.day_probabilistic(2, "hail"));
	ASSERT_TRUE(feeds.day_probabilistic(3, "severe"));
	EXPECT_EQ(outcome_of([&] { return feeds.day4_8(4); }), ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([&] { return feeds.day4_8(8); }), ErrorCode::ParseError);
	ASSERT_TRUE(archive.watches("202605191200&x=1"));
	ASSERT_TRUE(archive.storm_reports("2026-05-19T12:00:00+00:00", "2026-05-20T12:00:00+00:00",
									  "ICT&sts=1900-01-01"));

	const std::string outlook = "https://www.spc.noaa.gov/products/outlook/";
	const std::string iem = "https://mesonet.agron.iastate.edu/";
	EXPECT_EQ(transport->requests,
			  (std::vector<std::string>{
				  outlook + "day2otlk_cat.nolyr.geojson",
				  outlook + "day1otlk_torn.nolyr.geojson",
				  outlook + "day2otlk_hail.nolyr.geojson",
				  outlook + "day3otlk_prob.nolyr.geojson",
				  outlook + "day4otlk_prob.nolyr.geojson",
				  outlook + "day8otlk_prob.nolyr.geojson",
				  iem + "json/spcwatch.py?ts=202605191200%26x%3D1",
				  iem + "geojson/lsr.geojson?sts=2026-05-19T12%3A00%3A00%2B00%3A00"
						"&ets=2026-05-20T12%3A00%3A00%2B00%3A00&wfos=ICT%26sts%3D1900-01-01",
			  }));
}

constexpr std::string_view kQuietDay4 =
	R"({"type":"FeatureCollection","features":[{"type":"Feature",
	"geometry":{"type":"GeometryCollection","geometries":[]},
	"properties":{"DN":0,"LABEL":"Potential Too Low","ISSUE":"202612020953",
	"VALID":"202612051200","EXPIRE":"202612061200"}}]})";

TEST(Day48Map, QuietIsDatedAndDistinctFromMissingOrInvalidData) {
	using namespace std::chrono;
	const Result<Day48Map> map = parse_day4_8_map(kQuietDay4, 4);
	ASSERT_TRUE(map) << map.error().message;
	EXPECT_TRUE(map->empty());
	EXPECT_EQ(map->quiet_reason(), "Potential Too Low");
	EXPECT_EQ(map->day(), 4);
	EXPECT_EQ(map->issued_at(), sys_days{December / 2 / 2026} + 9h + 53min);
	EXPECT_EQ(map->valid_from(), sys_days{December / 5 / 2026} + 12h);
	EXPECT_EQ(map->valid_until(), sys_days{December / 6 / 2026} + 12h);
	EXPECT_EQ(map->probability_at({-97, 38}).value(), std::nullopt);
	for (const LonLat point :
		 {LonLat{-181, 0}, LonLat{0, 91}, LonLat{std::numeric_limits<double>::quiet_NaN(), 0}}) {
		EXPECT_EQ(outcome_of([&] { return map->probability_at(point); }),
				  ErrorCode::InvalidRequest);
	}
	EXPECT_EQ(outcome_of([] { return parse_day4_8_map(kQuietDay4, 5); }), ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([] { return parse_day4_8_map("", 3); }), ErrorCode::InvalidRequest);
}

TEST(Day48Map, ChecksDayBeforeFetchAndDistinguishesMissingFromEmpty) {
	const std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	transport->responses = {{404, "", {}}, empty_feature_collection()};
	const StaticFeedClient client{transport};
	EXPECT_EQ(outcome_of([&] { return client.day4_8_map(9); }), ErrorCode::InvalidRequest);
	EXPECT_EQ(outcome_of([&] { return client.day4_8_map(8); }), ErrorCode::FeedUnavailable);
	EXPECT_EQ(outcome_of([&] { return client.day4_8_map(4); }), ErrorCode::ParseError);
	ASSERT_EQ(transport->requests.size(), 2u);
	EXPECT_EQ(transport->requests.front(),
			  "https://www.spc.noaa.gov/products/outlook/day8otlk_prob.nolyr.geojson");
}

TEST(Day48Map, ComparesOnlyLaterIssuesForTheSamePeriod) {
	using namespace std::chrono;
	const std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	transport->responses = {{200, read_fixture("day5prob_20260514.nolyr.geojson"), {}},
							{200, read_fixture("day4prob_20260515.nolyr.geojson"), {}}};
	const StaticFeedClient client{transport};
	const Day48Map first =
		client.archived_day4_8_map(5, May / 14 / 2026, Day48Cycle::Daily).value();
	const Day48Map next = client.archived_day4_8_map(4, May / 15 / 2026, Day48Cycle::Daily).value();
	EXPECT_EQ(transport->requests.front(), "https://www.spc.noaa.gov/products/exper/day4-8/"
										   "archive/2026/day5prob_20260514.nolyr.geojson");
	const LonLat wichita{-97.34, 37.69};
	const Day48Comparison change = first.compare_at(wichita, next).value();
	EXPECT_EQ(change.earlier, 0.15);
	EXPECT_EQ(change.later, 0.30);
	EXPECT_TRUE(next.quiet_reason().empty());
	const Day48Map other = parse_day4_8_map(read_fixture("day4prob.nolyr.geojson"), 4).value();
	EXPECT_EQ(outcome_of([&] { return first.compare_at(wichita, other); }),
			  ErrorCode::InvalidRequest);
	EXPECT_FALSE(next.compare_at(wichita, first));
	EXPECT_FALSE(first.compare_at(wichita, first));
	EXPECT_FALSE(first.compare_at({0, 91}, next));
}

TEST(Day48Map, SelectsTheArchiveSlotWithoutSubstitutingOtherIssues) {
	using namespace std::chrono;
	constexpr year_month_day date = December / 2 / 2026;
	const std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	detail::Json update = detail::parse_root_or_throw(kQuietDay4);
	update["features"][0]["properties"]["ISSUE"] = "202612022142";
	update["features"][0]["properties"]["LABEL"] = "Predictability Too Low";
	const HttpResponse morning{200, std::string{kQuietDay4}, {}};
	const HttpResponse evening{200, glz::write_json(update).value(), {}};
	transport->responses = {morning, evening, {404, "", {}}, morning, evening, morning, evening};
	const StaticFeedClient client{transport};
	const auto fetch = [&](Day48Cycle cycle) { return client.archived_day4_8_map(4, date, cycle); };
	EXPECT_FALSE(client.archived_day4_8_map(9, date, Day48Cycle::Daily));
	EXPECT_FALSE(client.archived_day4_8_map(4, February / 29 / 2026, Day48Cycle::Daily));
	EXPECT_EQ(outcome_of([&] { return fetch(static_cast<Day48Cycle>(123)); }),
			  ErrorCode::InvalidRequest);
	EXPECT_TRUE(transport->requests.empty());
	const Day48Map initial = fetch(Day48Cycle::Initial1000).value();
	const Day48Map later = fetch(Day48Cycle::Update2130).value();
	EXPECT_EQ(later.quiet_reason(), "Predictability Too Low");
	const Day48Comparison quiet = initial.compare_at({0, 0}, later).value();
	EXPECT_FALSE(quiet.earlier);
	EXPECT_FALSE(quiet.later);
	EXPECT_EQ(outcome_of([&] { return fetch(Day48Cycle::Initial0900); }), ErrorCode::NotFound);
	const std::string base =
		"https://www.spc.noaa.gov/products/outlook/archive/2026/day4otlk_20261202_";
	EXPECT_EQ(transport->requests, (std::vector<std::string>{base + "1000_prob.nolyr.geojson",
															 base + "2130_prob.nolyr.geojson",
															 base + "0900_prob.nolyr.geojson"}));
	EXPECT_EQ(outcome_of([&] { return fetch(Day48Cycle::Update2130); }), ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([&] { return fetch(Day48Cycle::Initial1000); }), ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([&] {
				  return client.archived_day4_8_map(4, December / 3 / 2026, Day48Cycle::Daily);
			  }),
			  ErrorCode::ParseError);
	EXPECT_TRUE(fetch(Day48Cycle::Daily));
}

TEST(Day48Map, ReturnsHighestDrawnProbabilityExcludingHolesButKeepingIslands) {
	detail::Json root = detail::parse_root_or_throw(read_fixture("day4prob.nolyr.geojson"));
	detail::Json& features = root["features"];
	features[0]["geometry"] = detail::parse_root_or_throw(
		R"({"type":"MultiPolygon","coordinates":[[[[0,0],[8,0],[8,8],[0,8],[0,0]],
		[[2,2],[6,2],[6,6],[2,6],[2,2]]],[[[3,3],[5,3],[5,5],[3,5],[3,3]]]]})");
	features.get_array().push_back(features[0]);
	features[0]["properties"]["DN"] = 30;
	features[0]["properties"]["LABEL"] = "0.30";
	features[0]["geometry"] = detail::parse_root_or_throw(
		R"({"type":"Polygon","coordinates":[[[0,0],[2,0],[2,2],[0,2],[0,0]],
		[[0.25,0.25],[0.25,0.75],[0.75,0.75],[0.75,0.25],[0.25,0.25]]]})");
	const auto parse = [&] { return parse_day4_8_map(glz::write_json(root).value(), 4); };
	const Result<Day48Map> map = parse();
	ASSERT_TRUE(map) << map.error().message;
	EXPECT_FALSE(map->empty());
	EXPECT_EQ(map->probability_at({1, 1}).value(), 0.30);
	EXPECT_EQ(map->probability_at({0.5, 0.5}).value(), 0.15);
	EXPECT_EQ(map->probability_at({7, 7}).value(), 0.15);
	EXPECT_EQ(map->probability_at({2.5, 4}).value(), std::nullopt);
	EXPECT_EQ(map->probability_at({4, 4}).value(), 0.15);
	EXPECT_EQ(map->probability_at({9, 9}).value(), std::nullopt);
	std::swap(features[0], features[1]);
	EXPECT_EQ(parse().value().probability_at({1, 1}).value(), 0.30);
	root["exceededTransferLimit"] = true;
	EXPECT_EQ(outcome_of(parse), ErrorCode::ParseError);
	root["exceededTransferLimit"] = false;
	root["features"][0]["geometry"]["coordinates"][0][1].get_array().pop_back();
	EXPECT_EQ(outcome_of(parse), ErrorCode::ParseError);
}

TEST(StaticFeed, RejectsRetiredDay48FilesEvenWhenNoAreasWereDrawn) {
	for (const std::string& body :
		 {read_fixture("day4prob.nolyr.geojson"), std::string{kQuietDay4}}) {
		const StaticFeedClient client{std::make_shared<FixedTransport>(body)};
		const Result<Day48OutlookPayload> result = client.day4_8(4);
		ASSERT_FALSE(result);
		EXPECT_EQ(result.error().code, ErrorCode::ParseError);
		EXPECT_TRUE(result.error().message.contains("stale")) << result.error().message;
		EXPECT_EQ(outcome_of([&] { return client.day4_8_map(4); }), ErrorCode::ParseError);
	}
}

TEST(StaticFeed, ReturnsTheCurrentDay4Probability) {
	using namespace std::chrono;
	const auto stamp = [](sys_time<hours> time) {
		const sys_days date = floor<days>(time);
		const year_month_day calendar{date};
		return std::format("{:04}{:02}{:02}{:02}00", static_cast<int>(calendar.year()),
						   static_cast<unsigned>(calendar.month()),
						   static_cast<unsigned>(calendar.day()), (time - date).count());
	};
	const sys_time<hours> issued = floor<hours>(system_clock::now()) - 1h;
	const sys_time<hours> start = floor<days>(issued) + days{3} + 12h;
	detail::Json root = detail::parse_root_or_throw(read_fixture("day4prob.nolyr.geojson"));
	detail::Json& fields = root["features"][0]["properties"];
	fields["ISSUE"] = stamp(issued);
	fields["VALID"] = stamp(start);
	fields["EXPIRE"] = stamp(start + days{1});
	const StaticFeedClient client{std::make_shared<FixedTransport>(glz::write_json(root).value())};
	const Result<Day48OutlookPayload> result = client.day4_8(4);
	ASSERT_TRUE(result) << result.error().message;
	ASSERT_EQ(result->features.size(), 1u);
	EXPECT_DOUBLE_EQ(result->features.front().probability, 0.15);
	const Result<Day48Map> map = client.day4_8_map(4);
	ASSERT_TRUE(map) << map.error().message;
	EXPECT_EQ(map->issued_at(), issued);
	EXPECT_EQ(map->probability_at({-92, 38}).value(), 0.15);
}

TEST(StaticFeed, ChecksDay48IssueBeforeDroppingQuietFeatures) {
	using namespace std::chrono;
	const sys_seconds issued = sys_days{December / 2 / 2026} + 9h + 53min;
	const detail::Json root = detail::parse_root_or_throw(kQuietDay4);
	EXPECT_TRUE(detail::current_day4_8(root, 4, issued).features.empty());
	EXPECT_TRUE(detail::current_day4_8(root, 4, issued + 24h - 1s).features.empty());
	EXPECT_THROW(detail::current_day4_8(root, 4, issued - 1s), std::runtime_error);
	EXPECT_THROW(detail::current_day4_8(root, 4, issued + 24h), std::runtime_error);
	EXPECT_THROW(detail::current_day4_8(root, 5, issued), std::runtime_error);
	for (const char* key : {"ISSUE", "VALID", "EXPIRE", "DN"}) {
		detail::Json missing = root;
		missing["features"][0]["properties"].get_object().erase(key);
		EXPECT_THROW(detail::current_day4_8(missing, 4, issued), std::runtime_error) << key;
	}
	detail::Json invalid = root;
	invalid["features"][0]["properties"]["EXPIRE"] = "202612071200";
	EXPECT_THROW(detail::current_day4_8(invalid, 4, issued), std::runtime_error);
	invalid = root;
	invalid["features"][0]["geometry"]["geometries"].get_array().emplace_back();
	EXPECT_THROW(detail::current_day4_8(invalid, 4, issued), std::runtime_error);
	invalid = root;
	invalid["features"].get_array().push_back(root["features"][0]);
	EXPECT_THROW(detail::current_day4_8(invalid, 4, issued), std::runtime_error);
}

TEST(StaticFeed, KeepsEveningForecastDaysAndRejectsMixedOrInvalidAreas) {
	using namespace std::chrono;
	const sys_seconds now = sys_days{May / 17 / 2026} + 8h;
	detail::Json root = detail::parse_root_or_throw(read_fixture("day4prob.nolyr.geojson"));
	detail::Json& features = root["features"];
	features[0]["properties"]["ISSUE"] = "202605162124";
	features.get_array().push_back(features[0]);
	EXPECT_EQ(detail::current_day4_8(root, 4, now).features.size(), 2u);
	features[1]["properties"]["ISSUE"] = "202605160859";
	EXPECT_THROW(detail::current_day4_8(root, 4, now), std::runtime_error);
	features[1] = features[0];
	features[1]["properties"]["LABEL"] = "0.30";
	EXPECT_THROW(detail::current_day4_8(root, 4, now), std::runtime_error);
	features[1]["properties"]["DN"] = "1e-323";
	features[1]["properties"]["LABEL"] = "0";
	EXPECT_THROW(detail::current_day4_8(root, 4, now), std::runtime_error);
	EXPECT_EQ(outcome_of([&] { return parse_day4_8_map(glz::write_json(root).value(), 4); }),
			  ErrorCode::ParseError);
	features[1] = features[0];
	features[1]["geometry"] = nullptr;
	EXPECT_THROW(detail::current_day4_8(root, 4, now), std::runtime_error);
	features[1]["geometry"] = detail::parse_root_or_throw(
		R"({"type":"MultiPolygon","coordinates":[[[[0,0],[1,0],[0,1],[0,0]]],[]]})");
	EXPECT_THROW(detail::current_day4_8(root, 4, now), std::runtime_error);
}

TEST(ClientRouting, UnsupportedRequestsFailBeforeNetworkAccess) {
	const std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	const StaticFeedClient feeds{transport};
	const ArcGISClient arcgis{transport};
	QueryParams kmz;
	kmz.f = "kmz";

	EXPECT_EQ(outcome_of([&] { return feeds.day_categorical(4); }), ErrorCode::InvalidRequest);
	EXPECT_EQ(outcome_of([&] { return feeds.day_probabilistic(2, "any"); }),
			  ErrorCode::InvalidRequest);
	EXPECT_EQ(outcome_of([&] { return feeds.day4_8(3); }), ErrorCode::InvalidRequest);
	EXPECT_EQ(outcome_of([&] { return feeds.day4_8(9); }), ErrorCode::InvalidRequest);
	EXPECT_EQ(outcome_of([&] { return arcgis.query_categorical(4); }), ErrorCode::InvalidRequest);
	EXPECT_EQ(outcome_of([&] { return arcgis.query_probabilistic(3, "hail"); }),
			  ErrorCode::InvalidRequest);
	EXPECT_EQ(outcome_of([&] { return arcgis.query_conditional_intensity(2, "severe"); }),
			  ErrorCode::InvalidRequest);
	EXPECT_EQ(outcome_of([&] { return arcgis.query_fire_weather(9); }), ErrorCode::InvalidRequest);
	EXPECT_EQ(outcome_of([&] { return arcgis.query_layer(ArcGISService::FireWeather, 1, kmz); }),
			  ErrorCode::InvalidRequest);
	for (const int service : {3, 99, 255}) {
		EXPECT_EQ(outcome_of([&] {
					  return arcgis.query_layer(static_cast<ArcGISService>(service), 0, {});
				  }),
				  ErrorCode::InvalidRequest)
			<< service;
	}
	EXPECT_TRUE(transport->requests.empty());
}

using LayerUrls = std::map<std::string, std::string, std::less<>>;

// The query URL of every layer in the checked-in layer contract, keyed by
// "<service>/<layer name>". tools/verify_arcgis_metadata.py checks that file
// against NOAA's live metadata, so routing follows the live layer table.
LayerUrls contract_layer_urls() {
	LayerUrls urls;
	const glz::expected<detail::Json, std::string> root =
		detail::parse_root(test::read_fixture("arcgis_layers_2026-09-03.json"));
	const detail::Json* services = root ? detail::lookup(*root, "services") : nullptr;
	if (services == nullptr || !services->is_array()) {
		ADD_FAILURE() << "the layer contract has no services array";
		return urls;
	}
	for (const detail::Json& service : services->get_array()) {
		const std::string url = detail::json_string(service, "url");
		const std::string base = url.substr(0, url.find('?'));
		for (const detail::Json& layer : detail::lookup(service, "layers")->get_array()) {
			const glz::generic::array_t& fields = layer.get_array();
			urls[detail::json_string(service, "name") + "/" + fields[1].get<std::string>()] =
				std::format("{}/{}/query?", base, fields[0].get<double>());
		}
	}
	return urls;
}

TEST(ArcGISClientRouting, EveryQueryUsesTheLayerTheContractNames) {
	const LayerUrls layers = contract_layer_urls();
	std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	transport->responses.assign(64, empty_feature_collection());
	const ArcGISClient client{transport};
	std::vector<std::string> expected;

	for (std::int32_t day = 1; day <= 3; ++day) {
		ASSERT_TRUE(client.query_categorical(day));
		expected.push_back(std::format("outlooks/Day {} Categorical Outlook", day));
	}
	const std::vector<std::pair<std::string_view, std::string_view>> hazards = {
		{"tornado", "Tornado"}, {"hail", "Hail"}, {"wind", "Wind"}};
	for (std::int32_t day = 1; day <= 2; ++day) {
		for (const auto& [hazard, title] : hazards) {
			ASSERT_TRUE(client.query_probabilistic(day, hazard));
			expected.push_back(std::format("outlooks/Day {} Probabilistic {} Outlook", day, title));
			ASSERT_TRUE(client.query_conditional_intensity(day, hazard));
			expected.push_back(std::format("outlooks/Day {} {} Conditional Intensity", day, title));
		}
	}
	ASSERT_TRUE(client.query_probabilistic(3, "severe"));
	expected.emplace_back("outlooks/Day 3 Probabilistic Outlook");
	ASSERT_TRUE(client.query_conditional_intensity(3, "severe"));
	expected.emplace_back("outlooks/Day 3 Severe Conditional Intensity");
	for (std::int32_t day = 4; day <= 8; ++day) {
		ASSERT_TRUE(client.query_day4_8(day));
		expected.push_back(std::format("outlooks/Day {} Probabilistic Outlook", day));
	}
	for (std::int32_t day = 1; day <= 8; ++day) {
		ASSERT_TRUE(client.query_fire_weather(day));
		if (day <= 2) {
			expected.push_back(std::format("fire-weather/Day {} Outlook", day));
			expected.push_back(std::format("fire-weather/Day {} Outlook Dry Thunderstorm", day));
		} else {
			expected.push_back(std::format("fire-weather/Day {} Dry Thunderstorm", day));
			expected.push_back(std::format("fire-weather/Day {} Winds and Low Humidity", day));
		}
	}
	ASSERT_TRUE(client.query_active_md());
	expected.emplace_back("mesoscale-discussions/SPC Mesoscale Discussion");

	ASSERT_EQ(transport->requests.size(), expected.size());
	for (std::size_t index = 0; index < expected.size(); ++index) {
		const LayerUrls::const_iterator layer = layers.find(expected[index]);
		ASSERT_NE(layer, layers.end()) << "no layer named " << expected[index];
		EXPECT_TRUE(transport->requests[index].starts_with(layer->second))
			<< expected[index] << ": " << transport->requests[index];
		// Fire weather layers are Web Mercator unless asked for degrees.
		if (expected[index].starts_with("fire-weather/")) {
			EXPECT_NE(transport->requests[index].find("&outSR=4326"), std::string::npos)
				<< transport->requests[index];
		}
	}
}

TEST(ArcGISClientRouting, FireWeatherMergesBothLayersOfTheDay) {
	// Days 1 and 2 publish an outlook and a dry-thunderstorm layer, whose dn
	// codes name different bands, so each layer keeps its own labels.
	for (const std::int32_t day : {1, 2}) {
		const std::string body =
			read_fixture(std::format("arcgis_day{}_fire_weather.esri.json", day));
		FireWeatherPayload expected = parse_fire_weather(body, day, FireWeatherLayer::Outlook);
		const FireWeatherPayload dry =
			parse_fire_weather(body, day, FireWeatherLayer::DryThunderstorm);
		expected.features.insert(expected.features.end(), dry.features.begin(), dry.features.end());

		const Result<FireWeatherPayload> result =
			ArcGISClient{std::make_shared<FixedTransport>(body)}.query_fire_weather(day);

		ASSERT_TRUE(result) << result.error().message;
		EXPECT_EQ(test::to_text(*result), test::to_text(expected)) << "day " << day;
	}
}

TEST(ArcGISClientRouting, FireWeatherIsAllOrNothingAcrossItsTwoMergedLayers) {
	// FireWeatherPayload cannot represent half a product.
	std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	const std::string body = R"({"features":[
		{"attributes":{"dn":5},"geometry":{"rings":[[[0,1],[1,1],[1,0],[0,0],[0,1]]]}}
	],"exceededTransferLimit":false})";
	// A 400 is not retryable, so the second layer fails on its first request.
	transport->responses = {{200, body, {}}, {400, "bad request", {}}};
	ArcGISClient client{transport};

	const Result<FireWeatherPayload> result = client.query_fire_weather(1);

	ASSERT_FALSE(result);
	EXPECT_EQ(result.error().code, ErrorCode::InvalidRequest);
	EXPECT_EQ(transport->requests.size(), 2u);
}

TEST(ArcGISClientRouting, AsksForAStableOrderWhilePaging) {
	std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	transport->responses = {empty_feature_collection(), empty_feature_collection()};
	const ArcGISClient client{transport};

	// Typed queries order by objectid; raw queries only when asked.
	ASSERT_TRUE(client.query_categorical(1));
	ASSERT_TRUE(client.query_layer(ArcGISService::Outlooks, 1, {}));

	ASSERT_EQ(transport->requests.size(), 2u);
	EXPECT_NE(transport->requests[0].find("&orderByFields=objectid"), std::string::npos);
	EXPECT_EQ(transport->requests[1].find("orderByFields"), std::string::npos);
}

TEST(ArcGISClientPaging, EncodesParametersAndFetchesEveryPage) {
	std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	transport->responses = {
		{200, truncated_page(2000), {}},
		{200, R"({"features":[],"exceededTransferLimit":false})", {}},
	};
	ArcGISClient client{transport};
	QueryParams params;
	params.where = "LABEL = 'SLGT'";
	params.out_fields = "LABEL,valid";
	params.geometry = R"({"xmin":-105,"ymin":39})";
	params.geometry_type = "esriGeometryEnvelope";

	const Result<std::vector<std::string>> result =
		client.query_layer(ArcGISService::Outlooks, 1, params);

	ASSERT_TRUE(result);
	ASSERT_EQ(result->size(), 2u);
	EXPECT_EQ((*result)[0], truncated_page(2000));
	EXPECT_EQ((*result)[1], R"({"features":[],"exceededTransferLimit":false})");
	ASSERT_EQ(transport->requests.size(), 2u);
	EXPECT_NE(transport->requests[0].find("where=LABEL%20%3D%20%27SLGT%27"), std::string::npos);
	EXPECT_NE(transport->requests[0].find("outFields=LABEL%2Cvalid"), std::string::npos);
	EXPECT_NE(transport->requests[0].find("geometry=%7B%22xmin%22%3A-105%2C%22ymin%22%3A39%7D"),
			  std::string::npos);
	EXPECT_NE(transport->requests[0].find("resultOffset=0"), std::string::npos);
	EXPECT_NE(transport->requests[1].find("resultOffset=2000"), std::string::npos);
}

TEST(ArcGISClientPaging, AdvancesTheOffsetByTheRecordsTheServerActuallyReturned) {
	// A page can be shorter than the 2000 requested; advancing by 2000 would
	// skip records.
	std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	transport->responses = {
		{200, truncated_page(3), {}},
		{200, truncated_page(2), {}},
		{200, R"({"features":[],"exceededTransferLimit":false})", {}},
	};
	ArcGISClient client{transport};

	const Result<std::vector<std::string>> result =
		client.query_layer(ArcGISService::Outlooks, 1, {});

	ASSERT_TRUE(result);
	ASSERT_EQ(transport->requests.size(), 3u);
	EXPECT_NE(transport->requests[0].find("resultOffset=0"), std::string::npos);
	EXPECT_NE(transport->requests[1].find("resultOffset=3"), std::string::npos);
	EXPECT_NE(transport->requests[2].find("resultOffset=5"), std::string::npos);
}

TEST(ArcGISClientPaging, TypedQueriesMergeFeaturesFromEveryPage) {
	const std::string feature =
		R"({"type":"Feature","properties":{"label":"TSTM"},)"
		R"("geometry":{"type":"Polygon","coordinates":[[[0,0],[1,0],[1,1],[0,0]]]}})";
	std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	transport->responses = {
		{200, R"({"features":[)" + feature + R"(],"exceededTransferLimit":true})", {}},
		{200, R"({"features":[)" + feature + "," + feature + R"(]})", {}},
	};
	const ArcGISClient client{transport};

	const Result<CategoricalOutlookPayload> result = client.query_categorical(1);

	ASSERT_TRUE(result) << result.error().message;
	EXPECT_EQ(result->features.size(), 3u);
	ASSERT_EQ(transport->requests.size(), 2u);
	EXPECT_NE(transport->requests[1].find("resultOffset=1"), std::string::npos);
}

TEST(ArcGISClientPaging, FailsWhenATruncatedPageCarriesNoRecords) {
	// The offset would never move. f=geojson may carry the flag under
	// `properties` only.
	for (
		const std::string body :
		{R"({"features":[],"exceededTransferLimit":true})",
		 R"({"type":"FeatureCollection","features":[],"properties":{"exceededTransferLimit":true}})"}) {
		const std::shared_ptr<FixedTransport> transport = std::make_shared<FixedTransport>(body);
		const ArcGISClient client{transport};

		const Result<std::vector<std::string>> raw =
			client.query_layer(ArcGISService::Outlooks, 1, {});
		const Result<CategoricalOutlookPayload> typed = client.query_categorical(1);

		ASSERT_FALSE(raw) << body;
		ASSERT_FALSE(typed) << body;
		EXPECT_EQ(raw.error().code, ErrorCode::ServerError) << body;
		EXPECT_EQ(typed.error().code, ErrorCode::ServerError) << body;
		EXPECT_EQ(typed.error().message, "ArcGIS reported a truncated page containing no records");
		EXPECT_EQ(transport->calls, 2) << body;
	}
}

TEST(ArcGISClientPaging, StopsAndFailsWhenTheServerNeverStopsReportingTruncation) {
	const std::shared_ptr<FixedTransport> transport =
		std::make_shared<FixedTransport>(truncated_page(1));
	const ArcGISClient client{transport};

	const Result<std::vector<std::string>> result =
		client.query_layer(ArcGISService::Outlooks, 1, {});

	ASSERT_FALSE(result);
	EXPECT_EQ(result.error().code, ErrorCode::ServerError);
	EXPECT_EQ(transport->calls, ArcGISPager{}.max_pages());
}

TEST(ArcGISClientPaging, ArcGISErrorsSentWithHttp200AreAskedOnce) {
	// ArcGIS reports failures with HTTP 200 and an error object. Its code is
	// the HTTP status only when it is one, and a missing or non-numeric code
	// is not made into a 400.
	struct Case {
		std::string_view error;
		ErrorCode code;
		std::int32_t http_status;
		std::string_view message;
		std::string_view detail;
	};
	const std::vector<Case> cases = {
		{R"({"code":400,"message":"Invalid or missing input parameters.","details":[]})",
		 ErrorCode::InvalidRequest, 400, "Invalid or missing input parameters.", "arcgisCode=400"},
		{R"({"code":400,"message":"Cannot perform query.",)"
		 R"("details":["'where' parameter is invalid.","Check field names."]})",
		 ErrorCode::InvalidRequest, 400, "Cannot perform query.",
		 "'where' parameter is invalid.; Check field names."},
		{R"({"code":403,"message":"Busy","details":[]})", ErrorCode::InvalidRequest, 403, "Busy",
		 "arcgisCode=403"},
		{R"({"code":498,"message":"Busy","details":[]})", ErrorCode::InvalidRequest, 498, "Busy",
		 "arcgisCode=498"},
		// The live body for a retired service. Unlike a static feed's 404, it is
		// a real fault: ArcGIS reports an empty product as 200 with no features.
		{R"({"code":404,"message":"Service outlooks/SPC_wx_outlks_RETIRED/MapServer not found ",)"
		 R"("details":[]})",
		 ErrorCode::NotFound, 404, "Service outlooks/SPC_wx_outlks_RETIRED/MapServer not found ",
		 "arcgisCode=404"},
		{R"({"code":1000,"message":"Unable to complete operation.","details":[]})",
		 ErrorCode::InvalidRequest, 0, "Unable to complete operation.", "arcgisCode=1000"},
		{R"({"message":"Query failed."})", ErrorCode::InvalidRequest, 0, "Query failed.",
		 "arcgisCode=0"},
		{R"({"code":null,"message":"Query failed."})", ErrorCode::InvalidRequest, 0,
		 "Query failed.", "arcgisCode=0"},
		{R"({"code":"abc","message":"Query failed."})", ErrorCode::InvalidRequest, 0,
		 "Query failed.", "arcgisCode=0"},
	};
	for (const Case& c : cases) {
		const std::shared_ptr<FixedTransport> transport =
			std::make_shared<FixedTransport>(std::format(R"({{"error":{}}})", c.error));
		const ArcGISClient client{transport};

		const Result<std::vector<std::string>> raw =
			client.query_layer(ArcGISService::Outlooks, 1, {});
		const Result<CategoricalOutlookPayload> typed = client.query_categorical(1);

		ASSERT_FALSE(raw) << c.error;
		ASSERT_FALSE(typed) << c.error;
		for (const Error& error : {raw.error(), typed.error()}) {
			EXPECT_EQ(error.code, c.code) << c.error;
			EXPECT_EQ(error.http_status, c.http_status) << c.error;
			EXPECT_EQ(error.message, c.message) << c.error;
			EXPECT_EQ(error.detail, c.detail) << c.error;
		}
		EXPECT_EQ(transport->calls, 2) << c.error;
	}
}

TEST(ArcGISClientPaging, TransientArcGISErrorsAreRetriedLikeTheSameHttpStatus) {
	// HTTP 429 and 503 are RateLimited and other 5xx ServerError, so the same
	// codes in an ArcGIS error object mean the same and are retried the same.
	// Each query waits out the client's real backoff, so they run side by side.
	using Outcome = std::pair<Result<std::vector<std::string>>, std::size_t>;
	const auto after_errors = [](std::int32_t code, std::size_t errors) {
		return std::async(std::launch::async, [code, errors]() -> Outcome {
			const std::shared_ptr<RecordingTransport> transport =
				std::make_shared<RecordingTransport>();
			transport->responses.assign(errors, {200, arcgis_error_body(code), {}});
			transport->responses.push_back(empty_feature_collection());
			Result<std::vector<std::string>> pages =
				ArcGISClient{transport}.query_layer(ArcGISService::Outlooks, 1, {});
			return {std::move(pages), transport->requests.size()};
		});
	};
	struct Run {
		std::int32_t code;
		ErrorCode after_every_attempt;
		std::future<Outcome> once;
		std::future<Outcome> every_attempt;
	};
	const std::size_t attempts = RetryPolicy{}.max_attempts;
	std::vector<Run> runs;
	for (const auto& [code, expected] :
		 {std::pair{429, ErrorCode::RateLimited}, std::pair{503, ErrorCode::RateLimited},
		  std::pair{500, ErrorCode::ServerError}}) {
		runs.push_back({code, expected, after_errors(code, 1), after_errors(code, attempts)});
	}

	for (Run& run : runs) {
		const auto [recovered, recovered_requests] = run.once.get();
		ASSERT_TRUE(recovered) << run.code << ": " << recovered.error().message;
		// The error body is not a page.
		EXPECT_EQ(*recovered, std::vector<std::string>{empty_feature_collection().body})
			<< run.code;
		EXPECT_EQ(recovered_requests, 2u) << run.code;

		const auto [failed, failed_requests] = run.every_attempt.get();
		ASSERT_FALSE(failed) << run.code;
		EXPECT_EQ(failed.error().code, run.after_every_attempt) << run.code;
		EXPECT_EQ(failed.error().http_status, run.code);
		EXPECT_EQ(failed.error().message, "Busy") << run.code;
		// The ArcGIS error itself, not one rebuilt from the status.
		EXPECT_EQ(failed.error().detail, std::format("arcgisCode={}", run.code));
		EXPECT_EQ(failed_requests, attempts) << run.code;
	}
}

TEST(ArcGISClientPaging, RetriesTheFailingPageWithoutRestartingTheQuery) {
	const std::string feature =
		R"({"type":"Feature","properties":{"label":"TSTM"},)"
		R"("geometry":{"type":"Polygon","coordinates":[[[0,0],[1,0],[1,1],[0,0]]]}})";
	std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	transport->responses = {
		{200, R"({"features":[)" + feature + R"(],"exceededTransferLimit":true})", {}},
		{200, arcgis_error_body(500), {}},
		{200, R"({"features":[)" + feature + R"(]})", {}},
	};
	const ArcGISClient client{transport};

	const Result<CategoricalOutlookPayload> result = client.query_categorical(1);

	ASSERT_TRUE(result) << result.error().message;
	EXPECT_EQ(result->features.size(), 2u);
	ASSERT_EQ(transport->requests.size(), 3u);
	EXPECT_NE(transport->requests[1].find("resultOffset=1"), std::string::npos);
	EXPECT_EQ(transport->requests[2], transport->requests[1]);
}

TEST(ArcGISClientPaging, ARetriedPageReportsItsLastAttempt) {
	std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	transport->responses = {{200, arcgis_error_body(503), {}}, {404, "gone", {}}};
	const ArcGISClient client{transport};

	const Result<std::vector<std::string>> result =
		client.query_layer(ArcGISService::Outlooks, 1, {});

	ASSERT_FALSE(result);
	EXPECT_EQ(result.error().code, ErrorCode::NotFound);
	EXPECT_EQ(result.error().http_status, 404);
	EXPECT_EQ(result.error().message, "gone");
	EXPECT_EQ(result.error().detail, "");
	EXPECT_EQ(transport->requests.size(), 2u);
}

// ===== Bounds on one call =====
//
// A response is bounded on its own: its size by the transport, its projection
// growth by the parser. A call that pages must not multiply either bound by
// the number of pages.

TEST(ArcGISClientLimits, ProjectionBudgetSpansEveryPageOfOneCall) {
	// 300 features need 1,139,700 added points: over the limit on one page, so
	// over it when split across two.
	struct Case {
		std::string_view name;
		ErrorCode (*run)(const ArcGISClient&);
		std::string_view label = "15";
	};
	const std::vector<Case> cases = {
		{"query_categorical",
		 [](const ArcGISClient& c) { return outcome_of([&c] { return c.query_categorical(1); }); },
		 "SLGT"},
		{"query_probabilistic",
		 [](const ArcGISClient& c) {
			 return outcome_of([&c] { return c.query_probabilistic(1, "hail"); });
		 }},
		{"query_day4_8",
		 [](const ArcGISClient& c) { return outcome_of([&c] { return c.query_day4_8(4); }); }},
		{"query_conditional_intensity",
		 [](const ArcGISClient& c) {
			 return outcome_of([&c] { return c.query_conditional_intensity(1, "tornado"); });
		 }},
		{"query_active_md",
		 [](const ArcGISClient& c) { return outcome_of([&c] { return c.query_active_md(); }); }},
	};
	for (const Case& test_case : cases) {
		std::shared_ptr<RecordingTransport> one_page = std::make_shared<RecordingTransport>();
		one_page->responses = {{200, mercator_page(300, false, test_case.label), {}}};
		EXPECT_EQ(test_case.run(ArcGISClient{one_page}), ErrorCode::ParseError) << test_case.name;

		std::shared_ptr<RecordingTransport> two_pages = std::make_shared<RecordingTransport>();
		two_pages->responses = {{200, mercator_page(150, true, test_case.label), {}},
								{200, mercator_page(150, false, test_case.label), {}}};
		EXPECT_EQ(test_case.run(ArcGISClient{two_pages}), ErrorCode::ParseError) << test_case.name;
		EXPECT_EQ(two_pages->requests.size(), 2u) << test_case.name;
	}
}

TEST(ArcGISClientLimits, ProjectionBudgetSpansBothFireWeatherLayers) {
	std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	transport->responses = {{200, mercator_page(150, false), {}},
							{200, mercator_page(150, false), {}}};
	const ArcGISClient client{transport};

	const Result<FireWeatherPayload> result = client.query_fire_weather(1);

	ASSERT_FALSE(result) << result->features.size() << " features";
	EXPECT_EQ(result.error().code, ErrorCode::ParseError);
	EXPECT_NE(result.error().message.find("added-point limit"), std::string::npos);
	EXPECT_EQ(transport->requests.size(), 2u);
}

TEST(ArcGISClientLimits, EachCallHasItsOwnProjectionBudget) {
	// 200 features need 759,800 added points: within the budget across two
	// pages, and again on the next call.
	const std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	transport->responses = {{200, mercator_page(100, true), {}},
							{200, mercator_page(100, false), {}},
							{200, mercator_page(200, false), {}}};
	const ArcGISClient client{transport};

	const Result<Day48OutlookPayload> paged = client.query_day4_8(4);
	const Result<Day48OutlookPayload> next = client.query_day4_8(4);

	ASSERT_TRUE(paged) << paged.error().message;
	EXPECT_EQ(paged->features.size(), 200u);
	ASSERT_TRUE(next) << next.error().message;
	EXPECT_EQ(next->features.size(), 200u);
}

TEST(ArcGISClientLimits, PagedQueriesBoundTheBytesOneCallAccepts) {
	// A custom transport enforces no response limit of its own.
	constexpr std::size_t kPageBytes = 1024UL * 1024UL;
	const std::size_t limit = ClientConfig{}.max_response_bytes;
	for (const bool typed : {false, true}) {
		const std::shared_ptr<PaddedPagesTransport> transport =
			std::make_shared<PaddedPagesTransport>(kPageBytes, true);
		const ArcGISClient client{transport};

		const ErrorCode outcome =
			typed ? outcome_of([&] { return client.query_categorical(1); })
				  : outcome_of([&] { return client.query_layer(ArcGISService::Outlooks, 1, {}); });

		EXPECT_EQ(outcome, ErrorCode::InvalidRequest) << "typed=" << typed;
		EXPECT_LT(transport->calls, ArcGISPager{}.max_pages()) << "typed=" << typed;
		EXPECT_LE(transport->bytes_served, limit + 2 * kPageBytes) << "typed=" << typed;
	}
}

TEST(ArcGISClientLimits, TheByteLimitSpansBothFireWeatherLayers) {
	// Each layer's one page is under the limit; together they pass it.
	const std::size_t limit = ClientConfig{}.max_response_bytes;
	std::shared_ptr<PaddedPagesTransport> transport =
		std::make_shared<PaddedPagesTransport>(limit / 2 + 1, false);
	const ArcGISClient client{transport};

	const Result<FireWeatherPayload> result = client.query_fire_weather(1);

	ASSERT_FALSE(result);
	EXPECT_EQ(result.error().code, ErrorCode::InvalidRequest) << result.error().message;
	EXPECT_EQ(transport->calls, 2);
}

TEST(ArcGISClientLimits, AnOversizedFirstPageLeavesNoRoomForASecond) {
	const std::size_t limit = ClientConfig{}.max_response_bytes;
	std::shared_ptr<PaddedPagesTransport> transport =
		std::make_shared<PaddedPagesTransport>(limit + 1, true);
	const ArcGISClient client{transport};

	const Result<std::vector<std::string>> result =
		client.query_layer(ArcGISService::Outlooks, 1, {});

	ASSERT_FALSE(result);
	EXPECT_EQ(result.error().code, ErrorCode::InvalidRequest) << result.error().message;
	EXPECT_EQ(transport->calls, 2);
}

TEST(ArcGISClientLimits, ASingleResponseIsTheTransportsToBound) {
	// The limit is on what paging adds: one response over it is accepted.
	const std::size_t limit = ClientConfig{}.max_response_bytes;
	std::shared_ptr<PaddedPagesTransport> transport =
		std::make_shared<PaddedPagesTransport>(limit + 1, false);
	const ArcGISClient client{transport};

	const Result<std::vector<std::string>> result =
		client.query_layer(ArcGISService::Outlooks, 1, {});

	ASSERT_TRUE(result) << result.error().message;
	ASSERT_EQ(result->size(), 1u);
	EXPECT_EQ((*result)[0].size(), transport->bytes_served);
}

TEST(CallBudget, CapsTheBytesOfEveryPageAfterTheFirst) {
	detail::CallBudget budget{10};
	EXPECT_TRUE(budget.admits(4));
	budget.charge(4);
	// An exact fit is allowed; one byte more is not.
	EXPECT_TRUE(budget.admits(6));
	EXPECT_FALSE(budget.admits(7));
	budget.charge(6);
	EXPECT_TRUE(budget.admits(0));
	EXPECT_FALSE(budget.admits(1));
}

TEST(CallBudget, AnOversizedFirstPageIsCountedButNotRefused) {
	detail::CallBudget budget{10};
	EXPECT_TRUE(budget.admits(11));
	budget.charge(11);
	EXPECT_FALSE(budget.admits(0));
	EXPECT_FALSE(budget.admits(1));
}

TEST(CallBudget, ZeroMeansNoByteLimit) {
	// As ClientConfig::max_response_bytes = 0 means for one response.
	detail::CallBudget budget{0};
	budget.charge(std::numeric_limits<std::size_t>::max() / 2);
	EXPECT_TRUE(budget.admits(std::numeric_limits<std::size_t>::max() / 2));
}

TEST(CallBudget, TakesItsByteLimitFromAnHttpClientTransport) {
	ClientConfig config;
	config.max_response_bytes = 4096;
	EXPECT_EQ(detail::call_byte_limit(HttpClient{config}), 4096u);
	config.max_response_bytes = 0;
	EXPECT_EQ(detail::call_byte_limit(HttpClient{config}), 0u);
	// Any other transport has no limit to read.
	EXPECT_EQ(detail::call_byte_limit(RecordingTransport{}), ClientConfig{}.max_response_bytes);
}

TEST(Feed404Semantics, OnlyAStaticFeed404MeansNoActiveOutlook) {
	// SPC's static products answer 404 when nothing is issued. A 404 from
	// ArcGIS or IEM is a real fault.
	const std::shared_ptr<RecordingTransport> transport = std::make_shared<RecordingTransport>();
	transport->responses.assign(3, {404, "<html><title>404 Not Found</title></html>", {}});

	const Result<CategoricalOutlookPayload> feed = StaticFeedClient{transport}.day_categorical(1);
	const Result<CategoricalOutlookPayload> arcgis = ArcGISClient{transport}.query_categorical(1);
	const Result<WatchPayload> archive = ArchiveClient{transport}.watches();

	ASSERT_FALSE(feed);
	EXPECT_EQ(feed.error().code, ErrorCode::FeedUnavailable);
	EXPECT_TRUE(feed.error().is_feed_unavailable());
	EXPECT_EQ(feed.error().http_status, 404);
	ASSERT_FALSE(arcgis);
	ASSERT_FALSE(archive);
	for (const Error& error : {arcgis.error(), archive.error()}) {
		EXPECT_EQ(error.code, ErrorCode::NotFound);
		EXPECT_FALSE(error.is_feed_unavailable());
	}
	EXPECT_EQ(transport->requests.size(), 3u);
}

TEST(ClientErrors, AnOversizedErrorBodyIsNotParsed) {
	const std::string small = R"({"error":{"code":500,"message":"Busy"}})";
	std::string big = R"({"error":{"code":500,"message":"Busy","pad":")";
	big += std::string(70 * 1024, 'x') + R"("}})";

	EXPECT_EQ(Error::from_response(500, small).message, "Busy");
	EXPECT_EQ(Error::from_response(500, big).message, big.substr(0, 256));
}

TEST(ClientErrors, OnlyStatuses500To599AreServerErrors) {
	EXPECT_EQ(Error::from_response(500, "").code, ErrorCode::ServerError);
	EXPECT_EQ(Error::from_response(599, "").code, ErrorCode::ServerError);
	EXPECT_EQ(Error::from_response(600, "").code, ErrorCode::Unknown);
}

TEST(ClientErrors, PreservesNonArcGisJsonErrorBodies) {
	const Error fast_api = Error::from_response(422, R"({"detail":"Invalid timestamp"})");
	EXPECT_EQ(fast_api.code, ErrorCode::Unknown);
	EXPECT_EQ(fast_api.message, R"({"detail":"Invalid timestamp"})");

	const Error rate_limit = Error::from_response(429, R"({"error":"Too many requests"})");
	EXPECT_EQ(rate_limit.code, ErrorCode::RateLimited);
	EXPECT_EQ(rate_limit.message, R"({"error":"Too many requests"})");

	const Error arcgis_no_msg = Error::from_response(500, R"({"error":{"code":500}})");
	EXPECT_EQ(arcgis_no_msg.message, "HTTP 500");

	const Error arcgis_helper_no_msg = Error::from_arcgis(500, R"({"error":{"code":500}})");
	EXPECT_EQ(arcgis_helper_no_msg.message, "ArcGIS error 500");
	EXPECT_EQ(arcgis_helper_no_msg.detail, "arcgisCode=500");
}

TEST(ClientErrors, AnAllocationFailureIsAnErrorNotAnException) {
	std::shared_ptr<OutOfMemoryTransport> transport = std::make_shared<OutOfMemoryTransport>();
	const ArcGISClient arcgis{transport};
	const StaticFeedClient feeds{transport};
	const ArchiveClient archive{transport};

	// One code for every client: the parsers' own.
	EXPECT_EQ(outcome_of([&] { return arcgis.query_layer(ArcGISService::Outlooks, 1, {}); }),
			  ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([&] { return arcgis.query_categorical(1); }), ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([&] { return arcgis.query_probabilistic(1, "tornado"); }),
			  ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([&] { return arcgis.query_conditional_intensity(1, "tornado"); }),
			  ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([&] { return arcgis.query_day4_8(4); }), ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([&] { return arcgis.query_fire_weather(1); }), ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([&] { return arcgis.query_active_md(); }), ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([&] { return feeds.day_categorical(1); }), ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([&] { return feeds.day_probabilistic(1, "tornado"); }),
			  ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([&] { return feeds.day4_8(4); }), ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([&] { return archive.watches(); }), ErrorCode::ParseError);
	EXPECT_EQ(outcome_of([&] { return archive.storm_reports("2026-05-19T12:00Z", "2026-05-20"); }),
			  ErrorCode::ParseError);
}

TEST(ClientErrors, AnExceptionOutsideStdFromATransportPropagates) {
	// Only a custom transport can throw one, and catching everything would also
	// swallow a thread cancellation's forced unwind.
	std::shared_ptr<ThrowsAfterAPageTransport> transport =
		std::make_shared<ThrowsAfterAPageTransport>();
	const ArcGISClient client{transport};

	EXPECT_THROW((void)client.query_categorical(1), int);
	EXPECT_EQ(transport->calls, 2);
}

/// What parse_categorical throws for `body`, or "" if it does not throw.
std::string parse_categorical_error(const std::string& body) {
	try {
		(void)parse_categorical(body, 1);
	} catch (const std::runtime_error& e) {
		return e.what();
	}
	return {};
}

/// "<code>: <message>" for a failed result.
template <typename T>
std::string failure(const Result<T>& result) {
	if (result) {
		return "succeeded";
	}
	return std::format("{}: {}", to_string(result.error().code), result.error().message);
}

TEST(ClientParity, AMalformedBodyFailsWithTheParsersMessage) {
	// Truncated bodies matter most: Glaze words some truncations differently
	// depending on how it reads the buffer. It also reads a number that ends
	// the input on a different path from one followed by more JSON.
	std::vector<std::string> bodies = {
		read_fixture("spc_404_no_active_outlook.html"),
		"",
		" ",
		"{",
		R"({"features":[)",
		R"({"features":[1,2)",
		R"({"a":"x")",
		R"({"features":[]}garbage)",
		R"({"features":[]}{})",
		R"({"features":[]} true)",
		"{\"features\":[]}\x01",
		std::string{R"({"features":[]})"} + '\0' + "{}",
		read_fixture("arcgis_day1_categorical.geojson").substr(0, 5000),
	};
	for (const std::string_view number :
		 {"1e", "1e+", "1E-", "1.", ".5", "01", "-", "+1", "1.e5"}) {
		bodies.emplace_back(number);
		bodies.push_back(std::format(R"({{"features":[{{"properties":{{"DN":{}}}}}]}})", number));
	}

	for (const std::string& body : bodies) {
		const std::string thrown = parse_categorical_error(body);
		ASSERT_FALSE(thrown.empty()) << "parse_categorical accepted: " << body.substr(0, 40);
		const std::string expected = "ParseError: " + thrown;
		const std::shared_ptr<FixedTransport> transport = std::make_shared<FixedTransport>(body);

		EXPECT_EQ(failure(ArcGISClient{transport}.query_categorical(1)), expected);
		EXPECT_EQ(failure(ArcGISClient{transport}.query_layer(ArcGISService::Outlooks, 1, {})),
				  expected);
		EXPECT_EQ(failure(StaticFeedClient{transport}.day_categorical(1)), expected);
		EXPECT_EQ(failure(ArchiveClient{transport}.watches()), expected);
	}
}

TEST(ClientParity, TrailingJsonWhitespaceIsAccepted) {
	const std::string body = "{\"features\":[]} \r\n\t";
	const std::shared_ptr<FixedTransport> transport = std::make_shared<FixedTransport>(body);

	EXPECT_NO_THROW((void)parse_categorical(body, 1));
	EXPECT_TRUE(ArcGISClient{transport}.query_categorical(1));
	EXPECT_TRUE(ArcGISClient{transport}.query_layer(ArcGISService::Outlooks, 1, {}));
	EXPECT_TRUE(StaticFeedClient{transport}.day_categorical(1));
	EXPECT_TRUE(ArchiveClient{transport}.watches());
}

/// Records when each request arrives.
class TimedTransport final : public HttpTransport {
public:
	mutable std::vector<std::chrono::steady_clock::time_point> arrivals;

	[[nodiscard]] Result<HttpResponse> get(std::string_view /*path*/) const override {
		arrivals.push_back(std::chrono::steady_clock::now());
		return HttpResponse{200, R"({"features":[]})", {}};
	}
};

TEST(ArchiveClientLimits, SendsTwoRequestsAtOnceThenOnePerSecond) {
	// IEM is a courtesy service; api.hpp promises 2 burst, then 1 per second.
	std::shared_ptr<TimedTransport> transport = std::make_shared<TimedTransport>();
	const ArchiveClient client{transport};

	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	for (int i = 0; i < 3; ++i) {
		ASSERT_TRUE(client.watches());
	}

	ASSERT_EQ(transport->arrivals.size(), 3u);
	// Two requests fit in the initial burst. Only the third needs a refill.
	const std::chrono::steady_clock::time_point refill = start + std::chrono::seconds{1};
	EXPECT_LT(transport->arrivals[1], refill);
	EXPECT_GE(transport->arrivals[2], refill);
}

TEST(Version, TheHeaderLibraryAndUserAgentCarryTheProjectVersion) {
	const ClientConfig config;

	EXPECT_EQ(std::string_view{SPC_VERSION_STRING}, SPC_PROJECT_VERSION);
	EXPECT_EQ(version(), SPC_PROJECT_VERSION);
	EXPECT_NE(config.user_agent.find(SPC_PROJECT_VERSION), std::string::npos)
		<< "user_agent \"" << config.user_agent << "\" does not carry version "
		<< SPC_PROJECT_VERSION;
}

} // namespace
