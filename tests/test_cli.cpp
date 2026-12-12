#include "cli.hpp"
#include "support/fixtures.hpp"
#include "support/transports.hpp"

#include <chrono>
#include <gtest/gtest.h>
#include <memory>
#include <sstream>
#include <string>

class GuidedLookup : public testing::Test {
protected:
	const std::shared_ptr<spc::test::RecordingTransport> http =
		std::make_shared<spc::test::RecordingTransport>();
	std::ostringstream output, errors;

	int run(const std::string& answers) {
		std::istringstream input(answers);
		const char* args[] = {"spc-outlook", "--guide"};
		const auto fixed_time = []() -> std::chrono::system_clock::time_point {
			using namespace std::chrono;
			return sys_days{May / 18 / 2026} + 13h + 5min;
		};
		return OutlookCommand{input, output, errors, http, fixed_time}.run(2, args);
	}

	void SetUp() override {
		http->responses.push_back(
			{200, spc::test::read_fixture("arcgis_day1_categorical.geojson"), {}});
	}
};

TEST_F(GuidedLookup, RetryShowsOnlyTheReplacementForTheSameDay) {
	http->responses.push_back({200, "{}", {}});
	http->responses.push_back(
		{200, spc::test::read_fixture("arcgis_day2_categorical.geojson"), {}});
	EXPECT_EQ(run("2\n-97.34\n37.69\nmaybe\nretry\nretry\n"), 0);
	ASSERT_EQ(http->requests.size(), 3U);
	EXPECT_EQ(http->requests[0], http->requests[1]);
	EXPECT_EQ(http->requests[0], http->requests[2]);
	EXPECT_TRUE(http->requests.front().contains("/9/query?"));
	EXPECT_TRUE(errors.str().contains("expired"));
	EXPECT_TRUE(errors.str().contains("ParseError"));
	EXPECT_TRUE(output.str().starts_with("NOAA Day 2: in effect"));
	EXPECT_TRUE(output.str().contains("Matches: ENH\n"));
	EXPECT_FALSE(output.str().contains("expired"));
}

TEST_F(GuidedLookup, SavedCopyDoesNotTurnALiveFailureIntoSuccess) {
	EXPECT_EQ(run("2\n-97.34\n37.69\nfile\nmissing.geojson\n" SPC_FIXTURES_DIR
				  "/arcgis_day2_categorical.geojson\n"),
			  1);
	EXPECT_EQ(http->requests.size(), 1U);
	EXPECT_TRUE(output.str().starts_with(
		"Live lookup failed. Showing a saved map only.\nSaved GeoJSON: in effect"));
	EXPECT_TRUE(output.str().contains("Issued: 2026-05-17 06:00Z\nTime since issue: 1d 7h 5m"));
	EXPECT_TRUE(output.str().contains("Matches: ENH\n"));
}

TEST_F(GuidedLookup, StopAfterExpiredDownloadKeepsErrorStatus) {
	EXPECT_EQ(run("2\n-97.34\n37.69\n\n"), 1);
	EXPECT_EQ(http->requests.size(), 1U);
	EXPECT_TRUE(output.str().empty());
}

TEST_F(GuidedLookup, EndOfInputAfterBadPathStaysOffline) {
	EXPECT_EQ(run("file\nmissing.geojson\n-97.34\n37.69\n"), 1);
	EXPECT_TRUE(http->requests.empty());
	EXPECT_TRUE(output.str().empty());
}

TEST_F(GuidedLookup, CorrectingASavedErrorPageStaysOffline) {
	EXPECT_EQ(run("file\n" SPC_FIXTURES_DIR
				  "/spc_404_no_active_outlook.html\n-97.34\n37.69\n" SPC_FIXTURES_DIR
				  "/arcgis_day2_categorical.geojson\n"),
			  0);
	EXPECT_TRUE(http->requests.empty());
	EXPECT_TRUE(errors.str().contains("ParseError"));
	EXPECT_TRUE(output.str().starts_with("Saved GeoJSON: in effect"));
	EXPECT_TRUE(output.str().contains("Matches: ENH\n"));
	EXPECT_FALSE(output.str().contains("Live lookup failed"));
}

TEST_F(GuidedLookup, CancellationBeforeLookupNeverFetches) {
	EXPECT_EQ(run("2\n181\n-97.34\n\n"), 2);
	EXPECT_TRUE(http->requests.empty());
	EXPECT_TRUE(output.str().empty());
}

TEST_F(GuidedLookup, EmptyReplacementIsNotAnAllClear) {
	http->responses = {{404, "", {}}, {200, R"({"type":"FeatureCollection","features":[]})", {}}};
	EXPECT_EQ(run("1\n0\n0\nretry\n"), 0);
	EXPECT_EQ(http->requests.size(), 2U);
	EXPECT_TRUE(errors.str().contains("No live result."));
	EXPECT_TRUE(output.str().starts_with("NOAA Day 1: validity unknown\nIssued: unknown\n"));
	EXPECT_TRUE(output.str().contains("Matches: none (empty outlook)"));
	EXPECT_TRUE(output.str().contains("not an all-clear"));
}
