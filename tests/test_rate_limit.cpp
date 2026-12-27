/// @file test_rate_limit.cpp
/// @brief RateLimiter: bad configs cannot crash or hang it, waits are
/// bounded, and the refill rate is exact.
///
/// Measure refill lower bounds from before construction. Only fail-fast
/// checks need an upper bound, well below the configured wait limit.

#include "spc/rate_limit.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <gtest/gtest.h>
#include <thread>
#include <vector>

namespace {

using namespace spc;
using std::chrono::milliseconds;
using std::chrono::steady_clock;

milliseconds elapsed_since(steady_clock::time_point start) {
	return std::chrono::duration_cast<milliseconds>(steady_clock::now() - start);
}

TEST(RateLimit, AZeroRefillIntervalIsClampedInsteadOfDividingByZero) {
	RateLimiter::Config config;
	config.refill_interval = milliseconds{0};
	RateLimiter limiter{config};

	EXPECT_GT(limiter.config().refill_interval.count(), 0);
	EXPECT_TRUE(limiter.try_acquire());
}

TEST(RateLimit, InitialTokensAreClampedToTheBucketSize) {
	RateLimiter::Config config;
	config.max_tokens = 2;
	config.initial_tokens = 9;
	RateLimiter limiter{config};

	EXPECT_EQ(limiter.available_tokens(), 2);
}

TEST(RateLimit, ResetRestoresTheStartingState) {
	RateLimiter::Config config;
	config.max_tokens = 3;
	config.initial_tokens = 1;
	config.refill_interval = std::chrono::hours{1};
	config.daily_limit = 5;
	RateLimiter limiter{config};
	ASSERT_TRUE(limiter.try_acquire());
	ASSERT_EQ(limiter.available_tokens(), 0);
	ASSERT_EQ(limiter.daily_requests_remaining(), 4);

	limiter.reset();

	EXPECT_EQ(limiter.available_tokens(), 1); // initial_tokens, not a full bucket
	EXPECT_EQ(limiter.daily_requests_remaining(), 5);
}

TEST(RateLimit, ScopedRateLimitReportsWhetherItGotAToken) {
	RateLimiter limiter{{.max_tokens = 1,
						 .refill_interval = std::chrono::hours{1},
						 .initial_tokens = 1,
						 .max_wait = milliseconds{0}}};

	const ScopedRateLimit first{limiter};
	EXPECT_TRUE(first);
	EXPECT_TRUE(first.acquired());

	const ScopedRateLimit second{limiter};
	EXPECT_FALSE(second);
	EXPECT_FALSE(second.acquired());
}

TEST(RateLimit, AZeroSizedBucketStillEarnsTokens) {
	// A bucket that can never hold a token would make acquire() hang.
	RateLimiter::Config config;
	config.max_tokens = 0;
	config.initial_tokens = 0;
	config.refill_interval = milliseconds{5};
	RateLimiter limiter{config};

	EXPECT_TRUE(limiter.acquire_for(milliseconds{1000}));
}

TEST(RateLimit, AnExhaustedDailyQuotaFailsFastInsteadOfWaitingForMidnight) {
	RateLimiter::Config config;
	config.daily_limit = 1;
	config.max_wait = std::chrono::seconds{5};
	RateLimiter limiter{config};

	ASSERT_TRUE(limiter.acquire());

	const steady_clock::time_point start = steady_clock::now();
	EXPECT_FALSE(limiter.acquire());
	EXPECT_FALSE(limiter.acquire_for(milliseconds{5000}));
	EXPECT_LT(elapsed_since(start).count(), 1000);
	EXPECT_EQ(limiter.daily_requests_remaining(), 0);
}

TEST(RateLimit, ABoundedWaitGivesUpAtOnceWhenNoTokenCanArriveInTime) {
	RateLimiter::Config config;
	config.max_tokens = 1;
	config.initial_tokens = 0;
	config.refill_interval = milliseconds{60000};
	RateLimiter limiter{config};

	const steady_clock::time_point start = steady_clock::now();
	EXPECT_FALSE(limiter.acquire_for(milliseconds{5000}));
	// Sleeping until the deadline would take the full 5 s.
	EXPECT_LT(elapsed_since(start).count(), 2500);
}

TEST(RateLimit, TokensNeverArriveFasterThanConfigured) {
	RateLimiter::Config config;
	config.max_tokens = 1;
	config.initial_tokens = 0;
	config.refill_interval = milliseconds{5};
	const steady_clock::time_point start = steady_clock::now();
	RateLimiter limiter{config};

	for (int count = 1; count <= 10; ++count) {
		ASSERT_TRUE(limiter.acquire());
		EXPECT_GE(steady_clock::now() - start, count * config.refill_interval) << count;
	}
}

TEST(RateLimit, ARefillKeepsThePartialInterval) {
	RateLimiter::Config config;
	config.max_tokens = 5;
	config.initial_tokens = 0;
	config.refill_interval = milliseconds{40};
	RateLimiter limiter{config};

	// Both deadlines start at the same point. The first refill should
	// preserve half an interval, and a late wake can only add tokens.
	const steady_clock::time_point start = steady_clock::now();
	std::this_thread::sleep_until(start + 3 * config.refill_interval / 2);
	ASSERT_TRUE(limiter.try_acquire());
	std::this_thread::sleep_until(start + 2 * config.refill_interval);
	EXPECT_TRUE(limiter.try_acquire());
}

TEST(RateLimit, AvailableTokensIncludesTokensEarnedWhileIdle) {
	RateLimiter::Config config;
	config.max_tokens = 3;
	config.initial_tokens = 0;
	config.refill_interval = milliseconds{1};
	const RateLimiter limiter{config};

	// Past saturation, extra scheduler delay cannot change the token count.
	std::this_thread::sleep_for((config.max_tokens + 1) * config.refill_interval);
	EXPECT_EQ(limiter.available_tokens(), config.max_tokens);
}

TEST(RateLimit, WithoutADailyCapNothingIsReportedRemaining) {
	RateLimiter::Config config;
	config.daily_limit = 0;
	RateLimiter limiter{config};

	ASSERT_TRUE(limiter.try_acquire());

	EXPECT_EQ(limiter.daily_requests_remaining(), 0);
}

TEST(RateLimit, ConcurrentCallersNeverGetMoreTokensThanTheBucketHolds) {
	RateLimiter::Config config;
	config.max_tokens = 5;
	config.initial_tokens = 5;
	config.refill_interval = milliseconds{60000};
	RateLimiter limiter{config};
	std::atomic<std::int32_t> granted{0};

	std::vector<std::thread> workers;
	workers.reserve(8);
	for (int t = 0; t < 8; ++t) {
		workers.emplace_back([&limiter, &granted] {
			for (int i = 0; i < 50; ++i) {
				if (limiter.try_acquire()) {
					granted.fetch_add(1);
				}
			}
		});
	}
	for (std::thread& worker : workers) {
		worker.join();
	}

	EXPECT_EQ(granted.load(), 5);
	EXPECT_EQ(limiter.available_tokens(), 0);
}

TEST(RateLimit, ExtremeDurationsDoNotOverflow) {
	RateLimiter::Config config;
	config.refill_interval = milliseconds::max();
	config.initial_tokens = 0;
	RateLimiter empty{config};
	EXPECT_EQ(empty.available_tokens(), 0);
	EXPECT_FALSE(empty.try_acquire());
	EXPECT_FALSE(empty.acquire_for(milliseconds::zero()));
	EXPECT_FALSE(empty.acquire_for(milliseconds{10}));
	EXPECT_FALSE(empty.acquire_for(milliseconds::max()));
	config.initial_tokens = 1;
	RateLimiter ready{config};
	EXPECT_TRUE(ready.acquire_for(milliseconds::max()));
}

} // namespace
