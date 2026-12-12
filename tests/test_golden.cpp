/// @file test_golden.cpp
/// @brief Each public parser's output on every fixture it reads, compared
/// byte for byte with tests/golden/<fixture>.txt. For static Day 4-8, replay
/// the live reader at the time of the capture, before the file went stale.
///
/// After an intended change, rerun with SPC_UPDATE_GOLDEN=1 to rewrite the
/// files, then review the diff.

#include "models/from_tree.hpp"
#include "spc/api.hpp"
#include "spc/models/convective.hpp"
#include "spc/models/fire_weather.hpp"
#include "spc/models/mesoscale.hpp"
#include "spc/models/outlook.hpp"
#include "spc/models/storm_report.hpp"
#include "spc/models/watch.hpp"
#include "support/fixtures.hpp"
#include "support/payload_text.hpp"
#include "support/transports.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <gtest/gtest.h>
#include <memory>
#include <optional>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace spc;
using test::quote;
using test::read_fixture;
using test::to_text;

enum class Product {
	Categorical,
	Probabilistic,
	ConditionalIntensity,
	Day48,
	FireWeather,
	Mesoscale,
	Watches,
	StormReports
};
enum class Source { StaticFeed, ArcGIS, Archive };

struct GoldenCase {
	const char* fixture;
	Source source;
	Product product;
	std::int32_t day = 0;
	const char* hazard = "";
};

// Names the case in gtest's failure output.
void PrintTo(const GoldenCase& golden, std::ostream* out) {
	*out << golden.fixture;
}

const std::vector<GoldenCase> kCases = {
	{"day1otlk_cat.nolyr.geojson", Source::StaticFeed, Product::Categorical, 1},
	{"day2otlk_cat.nolyr.geojson", Source::StaticFeed, Product::Categorical, 2},
	{"day3otlk_cat.nolyr.geojson", Source::StaticFeed, Product::Categorical, 3},
	{"arcgis_day1_categorical.geojson", Source::ArcGIS, Product::Categorical, 1},
	{"arcgis_day2_categorical.geojson", Source::ArcGIS, Product::Categorical, 2},
	{"arcgis_day3_categorical.geojson", Source::ArcGIS, Product::Categorical, 3},
	{"arcgis_day1_prob_tornado.geojson", Source::ArcGIS, Product::Probabilistic, 1, "tornado"},
	{"arcgis_day1_prob_hail.geojson", Source::ArcGIS, Product::Probabilistic, 1, "hail"},
	{"arcgis_day1_prob_wind.geojson", Source::ArcGIS, Product::Probabilistic, 1, "wind"},
	{"arcgis_day2_prob_wind.geojson", Source::ArcGIS, Product::Probabilistic, 2, "wind"},
	{"arcgis_day1_categorical.esri.json", Source::ArcGIS, Product::Categorical, 1},
	{"arcgis_day2_categorical.esri.json", Source::ArcGIS, Product::Categorical, 2},
	{"arcgis_day3_categorical.esri.json", Source::ArcGIS, Product::Categorical, 3},
	{"arcgis_day1_prob_tornado.esri.json", Source::ArcGIS, Product::Probabilistic, 1, "tornado"},
	{"arcgis_day1_prob_hail.esri.json", Source::ArcGIS, Product::Probabilistic, 1, "hail"},
	{"arcgis_day1_prob_wind.esri.json", Source::ArcGIS, Product::Probabilistic, 1, "wind"},
	{"arcgis_day2_prob_wind.esri.json", Source::ArcGIS, Product::Probabilistic, 2, "wind"},
	{"arcgis_day1_torn_conditional_intensity.esri.json", Source::ArcGIS,
	 Product::ConditionalIntensity, 1, "tornado"},
	{"day1otlk_torn.nolyr.geojson", Source::StaticFeed, Product::Probabilistic, 1, "tornado"},
	{"day4prob.nolyr.geojson", Source::StaticFeed, Product::Day48, 4},
	{"day4prob_20260515.nolyr.geojson", Source::StaticFeed, Product::Day48, 4},
	{"day5prob_20260514.nolyr.geojson", Source::StaticFeed, Product::Day48, 5},
	{"arcgis_day4_8_nonempty.synthetic.json", Source::ArcGIS, Product::Day48, 4},
	{"arcgis_day1_fire_weather.esri.json", Source::ArcGIS, Product::FireWeather, 1},
	{"arcgis_day2_fire_weather.esri.json", Source::ArcGIS, Product::FireWeather, 2},
	{"arcgis_mesoscale_discussion.esri.json", Source::ArcGIS, Product::Mesoscale},
	{"arcgis_mesoscale_discussion_noarea.esri.json", Source::ArcGIS, Product::Mesoscale},
	{"iem_spc_watch.json", Source::Archive, Product::Watches},
	{"iem_storm_reports.json", Source::Archive, Product::StormReports},
};

// Only these captured Esri fixtures require transcendental projection math.
// Round their test rendering to sub-millimeter degrees to ignore libm rounding.
std::string projected_fire_weather_text(std::string_view body, std::int32_t day) {
	FireWeatherPayload payload = parse_fire_weather(body, day, FireWeatherLayer::Outlook);
	for (FireWeatherFeature& feature : payload.features) {
		for (Polygon& ring : feature.rings) {
			for (LonLat& point : ring) {
				point.lon = std::round(point.lon * 1e9) / 1e9;
				point.lat = std::round(point.lat * 1e9) / 1e9;
			}
		}
	}
	return to_text(payload);
}

std::string parsed(const GoldenCase& c, std::string_view body) {
	switch (c.product) {
		case Product::Categorical:
			return to_text(parse_categorical(body, c.day));
		case Product::Probabilistic:
			return to_text(parse_probabilistic(body, c.day, c.hazard));
		case Product::ConditionalIntensity:
			return to_text(parse_conditional_intensity(body, c.day, c.hazard));
		case Product::Day48:
			return to_text(parse_day4_8(body, c.day));
		case Product::FireWeather:
			return projected_fire_weather_text(body, c.day);
		case Product::Mesoscale:
			return to_text(parse_mesoscale_discussions(body));
		case Product::Watches:
			return to_text(parse_watches(body));
		case Product::StormReports:
			return to_text(parse_storm_reports(body));
	}
	return {};
}

template <typename Payload>
std::string text_of(const Result<Payload>& result) {
	if (!result) {
		return std::format("error {}: {}", to_string(result.error().code), result.error().message);
	}
	return to_text(*result);
}

/// What the client that serves `c` returns when every response is `body`.
/// Fire weather is left out: its client merges two layers, which
/// ArcGISClientRouting.FireWeatherMergesBothLayersOfTheDay checks.
std::optional<std::string> fetched(const GoldenCase& c, const std::string& body) {
	const std::shared_ptr<test::FixedTransport> transport =
		std::make_shared<test::FixedTransport>(body);
	const StaticFeedClient feeds{transport};
	const ArcGISClient arcgis{transport};
	const ArchiveClient archive{transport};
	const bool from_feed = c.source == Source::StaticFeed;
	switch (c.product) {
		case Product::Categorical:
			return text_of(from_feed ? feeds.day_categorical(c.day)
									 : arcgis.query_categorical(c.day));
		case Product::Probabilistic:
			return text_of(from_feed ? feeds.day_probabilistic(c.day, c.hazard)
									 : arcgis.query_probabilistic(c.day, c.hazard));
		case Product::ConditionalIntensity:
			return text_of(arcgis.query_conditional_intensity(c.day, c.hazard));
		case Product::Day48:
			if (from_feed) {
				const Day48Map map = parse_day4_8_map(body, c.day).value();
				return to_text(detail::current_day4_8(detail::parse_root_or_throw(body), c.day,
													  map.issued_at()));
			}
			return text_of(arcgis.query_day4_8(c.day));
		case Product::FireWeather:
			return std::nullopt;
		case Product::Mesoscale:
			return text_of(arcgis.query_active_md());
		case Product::Watches:
			return text_of(archive.watches());
		case Product::StormReports:
			return text_of(archive.storm_reports("2024-04-26T00:00Z", "2024-04-27T00:00Z"));
	}
	return std::nullopt;
}

// Fixtures no public parser reads.
const std::vector<std::string_view> kNotParsed = {
	// Layer metadata, and an HTML error page that every parser rejects.
	"arcgis_layers_2026-09-03.json",
	"spc_404_no_active_outlook.html",
};

std::filesystem::path golden_path(std::string_view fixture) {
	return std::filesystem::path(SPC_GOLDEN_DIR) / std::format("{}.txt", fixture);
}

std::optional<std::string> read_file(const std::filesystem::path& path) {
	const std::ifstream file(path, std::ios::binary);
	if (!file) {
		return std::nullopt;
	}
	std::stringstream buffer;
	buffer << file.rdbuf();
	return buffer.str();
}

bool updating() {
	const char* flag = std::getenv("SPC_UPDATE_GOLDEN");
	return flag != nullptr && std::string_view{flag} == "1";
}

/// Up to 120 characters of `line` around `column`; ring lines run long.
std::string_view excerpt(std::string_view line, std::size_t column) {
	const std::size_t start = column > 40 ? column - 40 : 0;
	return line.substr(std::min(start, line.size()), 120);
}

/// Where `actual` first departs from `expected`, as a line, a column, and
/// both versions of that line, escaped so a stray \r or tab shows.
std::string first_difference(std::string_view expected, std::string_view actual) {
	std::size_t line = 1;
	std::size_t line_start = 0;
	std::size_t i = 0;
	while (i < expected.size() && i < actual.size() && expected[i] == actual[i]) {
		if (expected[i] == '\n') {
			++line;
			line_start = i + 1;
		}
		++i;
	}
	const std::string_view want = expected.substr(line_start, expected.find('\n', i) - line_start);
	const std::string_view got = actual.substr(line_start, actual.find('\n', i) - line_start);
	return std::format("first difference at line {}, column {}\n  expected: {}\n  actual:   {}",
					   line, i - line_start + 1, quote(excerpt(want, i - line_start)),
					   quote(excerpt(got, i - line_start)));
}

class Golden : public testing::TestWithParam<GoldenCase> {};

TEST_P(Golden, MatchesTheSavedOutput) {
	const GoldenCase& golden = GetParam();
	const std::string body = read_fixture(golden.fixture);
	const std::string actual = parsed(golden, body);
	if (const std::optional<std::string> client = fetched(golden, body)) {
		EXPECT_TRUE(*client == actual) << "the client's result differs from the parser's: "
									   << first_difference(actual, *client);
	}
	const std::filesystem::path path = golden_path(golden.fixture);
	if (updating()) {
		std::filesystem::create_directories(path.parent_path());
		std::ofstream file(path, std::ios::binary);
		file << actual;
		ASSERT_TRUE(file.good()) << "cannot write " << path;
		return;
	}
	const std::optional<std::string> expected = read_file(path);
	ASSERT_TRUE(expected.has_value()) << path << " is missing. Create it with SPC_UPDATE_GOLDEN=1.";
	EXPECT_TRUE(actual == *expected)
		<< first_difference(*expected, actual)
		<< "\nIf the change is intended, rerun with SPC_UPDATE_GOLDEN=1 and review the diff.";
}

std::string case_name(const testing::TestParamInfo<GoldenCase>& info) {
	std::string name = info.param.fixture;
	std::ranges::replace_if(
		name, [](char c) { return std::isalnum(static_cast<unsigned char>(c)) == 0; }, '_');
	return name;
}

INSTANTIATE_TEST_SUITE_P(Parsers, Golden, testing::ValuesIn(kCases), case_name);

bool has_case(std::string_view fixture) {
	return std::ranges::any_of(kCases,
							   [fixture](const GoldenCase& c) { return c.fixture == fixture; });
}

/// Regular files under `root`, named by their path relative to it. Like
/// `make fixtures-check`, it skips dotfiles, such as a Finder .DS_Store, and
/// dot-directories.
std::vector<std::string> files_under(const std::filesystem::path& root) {
	std::vector<std::string> names;
	for (std::filesystem::recursive_directory_iterator it{root};
		 it != std::filesystem::recursive_directory_iterator{}; ++it) {
		if (it->path().filename().string().starts_with('.')) {
			if (it->is_directory()) {
				it.disable_recursion_pending();
			}
			continue;
		}
		if (it->is_regular_file()) {
			names.push_back(std::filesystem::relative(it->path(), root).generic_string());
		}
	}
	return names;
}

TEST(GoldenCoverage, EveryFixtureIsParsedOrListedAsNotParsed) {
	for (const std::string& name : files_under(SPC_FIXTURES_DIR)) {
		if (name == "README.md" || name == "SHA256SUMS") {
			continue;
		}
		EXPECT_TRUE(has_case(name) || std::ranges::find(kNotParsed, name) != kNotParsed.end())
			<< name << " needs a golden case in test_golden.cpp, or a kNotParsed entry";
	}
	for (const std::string_view name : kNotParsed) {
		EXPECT_TRUE(std::filesystem::exists(std::filesystem::path(SPC_FIXTURES_DIR) / name))
			<< name << " is listed in kNotParsed but missing";
	}
}

TEST(GoldenCoverage, EveryGoldenFileHasACase) {
	for (const std::string& name : files_under(SPC_GOLDEN_DIR)) {
		EXPECT_TRUE(name.ends_with(".txt") && has_case(name.substr(0, name.size() - 4)))
			<< name << " has no golden case; delete it";
	}
}

} // namespace
