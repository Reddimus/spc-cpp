/// @file retry.hpp
/// @brief Exponential backoff with jitter, honoring `Retry-After`.

#pragma once

#include "spc/error.hpp"
#include "spc/http_client.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

namespace spc {

/// When and how often to retry. The SPC and ArcGIS clients use the defaults;
/// `ArchiveClient` uses a slower policy because IEM is a courtesy service.
struct RetryPolicy {
	std::chrono::milliseconds initial_delay{200}; ///< wait before the first retry
	std::chrono::milliseconds max_delay{30000};	  ///< cap on any wait, `Retry-After` included
	double backoff_multiplier{2.0};				  ///< each wait is the last one times this
	double jitter_factor{0.1};		   ///< delay is scaled by a random factor in [1 - j, 1 + j]
	std::uint8_t max_attempts{3};	   ///< total tries; 0 is treated as 1
	bool retry_on_network_error{true}; ///< connection, TLS, and timeout failures
	bool retry_on_rate_limit{true};	   ///< HTTP 429 and 503
	bool retry_on_server_error{true};  ///< other HTTP 5xx
};

/// True when `policy` retries this status: 429 and 503 as rate limits, other
/// 5xx as server errors.
[[nodiscard]] inline bool should_retry(const HttpResponse& response,
									   const RetryPolicy& policy) noexcept {
	if (response.status_code == 429 || response.status_code == 503) {
		return policy.retry_on_rate_limit;
	}
	return policy.retry_on_server_error && response.status_code >= 500 &&
		   response.status_code < 600;
}

/// True for an `ErrorCode::NetworkError` when `policy` retries those.
[[nodiscard]] inline bool should_retry(const Error& error, const RetryPolicy& policy) noexcept {
	return policy.retry_on_network_error && error.code == ErrorCode::NetworkError;
}

/// Backoff before retry number `attempt` (1-based), jittered, then clamped to
/// [0, max_delay].
[[nodiscard]] inline std::chrono::milliseconds calculate_retry_delay(std::uint8_t attempt,
																	 const RetryPolicy& policy) {
	const std::chrono::milliseconds maximum =
		std::max(policy.max_delay, std::chrono::milliseconds::zero());
	const double max_ms = static_cast<double>(maximum.count());
	double delay_ms =
		std::min(static_cast<double>(
					 std::max(policy.initial_delay, std::chrono::milliseconds::zero()).count()),
				 max_ms);
	const double multiplier =
		std::isfinite(policy.backoff_multiplier) ? std::max(policy.backoff_multiplier, 0.0) : 1.0;
	for (std::uint8_t i = 1; i < attempt; ++i) {
		delay_ms = std::min(delay_ms * multiplier, max_ms);
	}
	const double spread =
		std::isfinite(policy.jitter_factor) ? std::clamp(policy.jitter_factor, 0.0, 1.0) : 0.0;
	if (spread > 0.0) {
		static thread_local std::mt19937 rng{std::random_device{}()};
		std::uniform_real_distribution<double> jitter(1.0 - spread, 1.0 + spread);
		delay_ms *= jitter(rng);
	}
	// Comparing before conversion also handles overflow and rounded INT64_MAX.
	if (!std::isfinite(delay_ms) || delay_ms >= max_ms) {
		return maximum;
	}
	return std::chrono::milliseconds{static_cast<std::int64_t>(delay_ms)};
}

/// The delay a `Retry-After: <seconds>` header asks for, or zero. The
/// HTTP-date form is not parsed.
[[nodiscard]] inline std::chrono::milliseconds retry_after(const HttpResponse& response) {
	constexpr std::string_view kName{"retry-after"};
	for (const std::pair<std::string, std::string>& header : response.headers) {
		const std::string& name = header.first;
		if (name.size() != kName.size()) {
			continue;
		}
		bool matches = true;
		for (std::size_t i = 0; i < name.size(); ++i) {
			const char lowered =
				name[i] >= 'A' && name[i] <= 'Z' ? static_cast<char>(name[i] - 'A' + 'a') : name[i];
			if (lowered != kName[i]) {
				matches = false;
				break;
			}
		}
		if (!matches) {
			continue;
		}
		// A custom transport may leave whitespace or a line ending around the value.
		constexpr std::string_view kWhitespace{" \t\r\n"};
		std::string_view value = header.second;
		const std::size_t start = value.find_first_not_of(kWhitespace);
		if (start == std::string_view::npos) {
			return std::chrono::milliseconds{0};
		}
		value.remove_prefix(start);
		value.remove_suffix(value.size() - value.find_last_not_of(kWhitespace) - 1);
		// Cap before converting so a huge value cannot overflow.
		constexpr std::int64_t kMaxSeconds = std::int64_t{365} * 24 * 60 * 60;
		std::int64_t seconds = 0;
		const std::from_chars_result parsed =
			std::from_chars(value.data(), value.data() + value.size(), seconds);
		if (parsed.ptr != value.data() + value.size()) {
			return std::chrono::milliseconds{0};
		}
		// Digits too many for int64 still ask for the longest wait.
		if (parsed.ec == std::errc::result_out_of_range && value.front() != '-') {
			seconds = kMaxSeconds;
		} else if (parsed.ec != std::errc{} || seconds <= 0) {
			return std::chrono::milliseconds{0};
		}
		return std::chrono::milliseconds{std::min(seconds, kMaxSeconds) * 1000};
	}
	return std::chrono::milliseconds{0};
}

/// Run `operation` (returning `Result<HttpResponse>`) until it succeeds with a
/// non-retryable status, fails with a non-retryable error, or runs out of
/// attempts. Sleeps the calling thread between attempts.
template <typename Operation>
[[nodiscard]] Result<HttpResponse> with_retry(Operation operation, const RetryPolicy& policy) {
	// A wider counter, so max_attempts = 255 cannot wrap.
	const std::uint16_t attempts = std::max<std::uint16_t>(1, policy.max_attempts);
	for (std::uint16_t attempt = 1;; ++attempt) {
		Result<HttpResponse> result = operation();
		const bool last = attempt >= attempts;
		const std::uint8_t attempt_number = static_cast<std::uint8_t>(attempt);

		if (result.has_value()) {
			if (last || !should_retry(*result, policy)) {
				return result;
			}
			// Wait at least as long as the server asked, up to max_delay.
			const std::chrono::milliseconds delay = std::min(
				std::max(calculate_retry_delay(attempt_number, policy), retry_after(*result)),
				std::max(policy.max_delay, std::chrono::milliseconds::zero()));
			std::this_thread::sleep_for(delay);
			continue;
		}
		if (last || !should_retry(result.error(), policy)) {
			return result;
		}
		std::this_thread::sleep_for(calculate_retry_delay(attempt_number, policy));
	}
}

} // namespace spc
