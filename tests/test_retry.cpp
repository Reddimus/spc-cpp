/// @file test_retry.cpp
/// @brief Retry arithmetic and the Retry-After contract.

#include "spc/http_client.hpp"
#include "spc/retry.hpp"

#include <chrono>
#include <cstdint>
#include <gtest/gtest.h>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace spc;

TEST(Retry, JitterCannotPushTheDelayPastMaxDelay) {
	// Jitter is applied before the clamp, so it cannot push past max_delay.
	RetryPolicy policy;
	policy.initial_delay = std::chrono::milliseconds{10000};
	policy.max_delay = std::chrono::milliseconds{30000};
	policy.jitter_factor = 0.5;

	for (std::uint8_t attempt = 1; attempt <= 8; ++attempt) {
		for (int sample = 0; sample < 64; ++sample) {
			const std::chrono::milliseconds delay = calculate_retry_delay(attempt, policy);
			EXPECT_LE(delay.count(), policy.max_delay.count());
			EXPECT_GE(delay.count(), 0);
		}
	}
}

TEST(Retry, ZeroMaxAttemptsStillPerformsTheRequestOnce) {
	RetryPolicy policy;
	policy.max_attempts = 0;
	int calls = 0;

	const Result<HttpResponse> result = with_retry(
		[&]() -> Result<HttpResponse> {
			++calls;
			return HttpResponse{200, "{}", {}};
		},
		policy);

	EXPECT_EQ(calls, 1);
	ASSERT_TRUE(result);
	EXPECT_EQ(result->status_code, 200);
}

TEST(Retry, NetworkErrorsAreRetriedOnlyWhenThePolicyAllows) {
	RetryPolicy policy;
	policy.initial_delay = std::chrono::milliseconds{1};
	int calls = 0;
	const auto failing = [&]() -> Result<HttpResponse> {
		++calls;
		return std::unexpected(Error::network("connection refused"));
	};

	policy.retry_on_network_error = false;
	const Result<HttpResponse> once = with_retry(failing, policy);
	EXPECT_EQ(calls, 1);
	ASSERT_FALSE(once);
	EXPECT_EQ(once.error().code, ErrorCode::NetworkError);

	calls = 0;
	policy.retry_on_network_error = true;
	(void)with_retry(failing, policy);
	EXPECT_EQ(calls, policy.max_attempts);
}

TEST(Retry, RateLimitAndServerPoliciesAreIndependent) {
	RetryPolicy policy;
	policy.retry_on_rate_limit = false;
	EXPECT_FALSE(should_retry(HttpResponse{429, "", {}}, policy));
	EXPECT_FALSE(should_retry(HttpResponse{503, "", {}}, policy));
	EXPECT_TRUE(should_retry(HttpResponse{500, "", {}}, policy));
	EXPECT_TRUE(should_retry(HttpResponse{599, "", {}}, policy));
	EXPECT_FALSE(should_retry(HttpResponse{600, "", {}}, policy));
	policy.retry_on_rate_limit = true;
	policy.retry_on_server_error = false;
	EXPECT_TRUE(should_retry(HttpResponse{503, "", {}}, policy));
	EXPECT_FALSE(should_retry(HttpResponse{500, "", {}}, policy));
}

TEST(Retry, MaxAttemptsAtTheTopOfTheRangeTerminates) {
	// 255 attempts must end, not wrap the counter.
	RetryPolicy policy;
	policy.max_attempts = 255;
	policy.initial_delay = std::chrono::milliseconds{0};
	policy.max_delay = std::chrono::milliseconds{0};
	policy.jitter_factor = 0.0;
	int calls = 0;

	const Result<HttpResponse> result = with_retry(
		[&]() -> Result<HttpResponse> {
			++calls;
			return std::unexpected(Error::network("boom"));
		},
		policy);

	EXPECT_EQ(calls, 255);
	ASSERT_FALSE(result);
}

TEST(Retry, HonoursRetryAfterInsteadOfTheComputedBackoff) {
	RetryPolicy policy;
	policy.max_attempts = 2;
	policy.initial_delay = std::chrono::milliseconds{1};
	policy.max_delay = std::chrono::milliseconds{150};
	policy.jitter_factor = 0.0;

	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	const Result<HttpResponse> result = with_retry(
		[]() -> Result<HttpResponse> {
			return HttpResponse{429, "slow down", {{"Retry-After", "60"}}};
		},
		policy);
	const std::chrono::milliseconds waited = std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now() - start);

	ASSERT_TRUE(result);
	EXPECT_EQ(result->status_code, 429);
	// 60 s clamped to max_delay, not the 1 ms backoff.
	EXPECT_GE(waited.count(), 100);
}

TEST(Retry, RetryAfterReadsWholeSecondsUpToAYear) {
	// A custom transport may leave whitespace or a line ending around the
	// value. Anything else that is not a positive whole number asks for no
	// wait, and a huge one, even past int64, asks for the longest.
	constexpr std::chrono::milliseconds kNone{0};
	constexpr std::chrono::milliseconds kYear = std::chrono::hours{24 * 365};
	constexpr std::chrono::milliseconds k30s = std::chrono::seconds{30};
	const std::vector<std::pair<std::string_view, std::chrono::milliseconds>> cases = {
		{" \t30 ", k30s},
		{"30\r", k30s},
		{"30\n", k30s},
		{"30\r\n", k30s},
		{" \t30 \r\n", k30s},
		{"\r\n30\r\n", k30s},
		{"99999999999999999", kYear},
		{"9223372036854775807", kYear},
		{"99999999999999999999", kYear},
		{"99999999999999999999\r\n", kYear},
		{"30seconds", kNone},
		{"30.5", kNone},
		{"1e2", kNone},
		{"30 5", kNone},
		{"+30", kNone},
		{"-1", kNone},
		{"-1\r\n", kNone},
		{"-99999999999999999999", kNone},
		{"\r\n", kNone},
		{"\r", kNone},
		{"\n", kNone},
		{" \r\n", kNone},
		{"30\r\n60", kNone},
		{"30\n5", kNone},
		{"30\r5", kNone},
	};
	for (const auto& [value, expected] : cases) {
		for (const char* name : {"Retry-After", "retry-after"}) {
			EXPECT_EQ(retry_after(HttpResponse{429, "", {{name, std::string{value}}}}), expected)
				<< name << ": " << value;
		}
	}
}

TEST(Retry, IgnoresAnUnparseableRetryAfterAndFallsBackToTheBackoff) {
	RetryPolicy policy;
	policy.max_attempts = 2;
	policy.initial_delay = std::chrono::milliseconds{1};
	policy.max_delay = std::chrono::milliseconds{5000};
	policy.jitter_factor = 0.0;

	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	const Result<HttpResponse> result = with_retry(
		[]() -> Result<HttpResponse> {
			// The HTTP-date form, which the SDK does not parse.
			return HttpResponse{503, "", {{"retry-after", "Wed, 21 Oct 2026 07:28:00 GMT"}}};
		},
		policy);
	const std::chrono::milliseconds waited = std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now() - start);

	ASSERT_TRUE(result);
	EXPECT_LT(waited.count(), 1000);
}

TEST(Retry, InvalidAndExtremePoliciesRemainBounded) {
	spc::RetryPolicy policy;
	policy.jitter_factor = 0.0;
	policy.max_delay = std::chrono::milliseconds{-1};
	EXPECT_EQ(spc::calculate_retry_delay(2, policy), std::chrono::milliseconds::zero());
	policy.max_delay = std::chrono::milliseconds::max();
	policy.initial_delay = policy.max_delay;
	EXPECT_EQ(spc::calculate_retry_delay(1, policy), policy.max_delay);
	policy.initial_delay = std::chrono::milliseconds{10};
	policy.backoff_multiplier = std::numeric_limits<double>::quiet_NaN();
	policy.jitter_factor = std::numeric_limits<double>::infinity();
	EXPECT_EQ(spc::calculate_retry_delay(2, policy), std::chrono::milliseconds{10});
	policy.backoff_multiplier = std::numeric_limits<double>::max();
	EXPECT_EQ(spc::calculate_retry_delay(255, policy), policy.max_delay);
}

TEST(Retry, ACappedDelayStillHasJitter) {
	// Capped by backoff on a later attempt, or by an initial delay over the cap.
	for (const auto& [initial_delay, attempt] :
		 {std::pair{std::chrono::milliseconds{200}, std::uint8_t{10}},
		  std::pair{std::chrono::milliseconds{5000}, std::uint8_t{1}}}) {
		spc::RetryPolicy policy;
		policy.initial_delay = initial_delay;
		policy.max_delay = std::chrono::milliseconds{1000};
		policy.jitter_factor = 0.25;
		bool saw_shorter = false;
		for (int sample = 0; sample < 100; ++sample) {
			const std::chrono::milliseconds delay = spc::calculate_retry_delay(attempt, policy);
			EXPECT_GE(delay.count(), 750);
			EXPECT_LE(delay, policy.max_delay);
			saw_shorter = saw_shorter || delay < policy.max_delay;
		}
		EXPECT_TRUE(saw_shorter) << "attempt " << int{attempt};
	}
}

} // namespace
