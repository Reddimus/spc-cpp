/// @file test_retry.cpp
/// @brief Retry arithmetic and the Retry-After contract.

#include "spc/http_client.hpp"
#include "spc/retry.hpp"

#include <chrono>
#include <cstdint>
#include <gtest/gtest.h>
#include <limits>
#include <string>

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

TEST(Retry, RetryAfterRejectsPartialNumbers) {
	for (const std::string_view value : {"30seconds", "30.5", "1e2", "30 5", "+30", "-1"}) {
		EXPECT_EQ(retry_after(HttpResponse{429, "", {{"Retry-After", std::string{value}}}}),
				  std::chrono::milliseconds{0})
			<< value;
	}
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

TEST(Retry, RetryAfterToleratesSurroundingWhitespace) {
	const HttpResponse response{429, "", {{"retry-after", " \t30 "}}};

	EXPECT_EQ(retry_after(response), std::chrono::seconds{30});
}

TEST(Retry, RetryAfterToleratesTrailingLineEndings) {
	for (const std::string_view value : {"30\r", "30\n", "30\r\n", " \t30 \r\n", "\r\n30\r\n"}) {
		EXPECT_EQ(retry_after(HttpResponse{429, "", {{"Retry-After", std::string{value}}}}),
				  std::chrono::seconds{30})
			<< value;
	}

	EXPECT_EQ(retry_after(HttpResponse{429, "", {{"Retry-After", "99999999999999999999\r\n"}}}),
			  std::chrono::hours{24 * 365});

	for (const std::string_view value :
		 {"\r\n", "\r", "\n", " \r\n", "30\r\n60", "30\n5", "30\r5", "-1\r\n"}) {
		EXPECT_EQ(retry_after(HttpResponse{429, "", {{"Retry-After", std::string{value}}}}),
				  std::chrono::milliseconds{0})
			<< value;
	}
}

TEST(Retry, AHugeRetryAfterIsCappedInsteadOfOverflowing) {
	const HttpResponse response{429, "", {{"Retry-After", "99999999999999999"}}};

	const std::chrono::milliseconds delay = retry_after(response);

	EXPECT_GT(delay.count(), 0);
	EXPECT_LE(delay, std::chrono::hours{24 * 365});
}

TEST(Retry, ARetryAfterBeyondInt64IsCappedLikeAnyHugeValue) {
	const HttpResponse fits{429, "", {{"Retry-After", "9223372036854775807"}}};
	const HttpResponse too_big{429, "", {{"Retry-After", "99999999999999999999"}}};
	const HttpResponse negative{429, "", {{"Retry-After", "-99999999999999999999"}}};

	EXPECT_EQ(retry_after(too_big), retry_after(fits));
	EXPECT_EQ(retry_after(fits), std::chrono::hours{24 * 365});
	EXPECT_EQ(retry_after(negative).count(), 0);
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

TEST(Retry, CappedBackoffStillHasJitter) {
	spc::RetryPolicy policy;
	policy.initial_delay = std::chrono::milliseconds{200};
	policy.max_delay = std::chrono::milliseconds{1000};
	policy.jitter_factor = 0.25;
	bool saw_shorter = false;
	for (int sample = 0; sample < 100; ++sample) {
		const std::chrono::milliseconds delay = spc::calculate_retry_delay(10, policy);
		EXPECT_GE(delay.count(), 750);
		EXPECT_LE(delay, policy.max_delay);
		saw_shorter = saw_shorter || delay < policy.max_delay;
	}
	EXPECT_TRUE(saw_shorter);
}

TEST(Retry, CappedInitialDelayStillHasJitterOnFirstAttempt) {
	spc::RetryPolicy policy;
	policy.initial_delay = std::chrono::milliseconds{5000};
	policy.max_delay = std::chrono::milliseconds{1000};
	policy.jitter_factor = 0.25;
	bool saw_shorter = false;
	for (int sample = 0; sample < 100; ++sample) {
		const std::chrono::milliseconds delay = spc::calculate_retry_delay(1, policy);
		EXPECT_GE(delay.count(), 750);
		EXPECT_LE(delay, policy.max_delay);
		saw_shorter = saw_shorter || delay < policy.max_delay;
	}
	EXPECT_TRUE(saw_shorter);
}

} // namespace
