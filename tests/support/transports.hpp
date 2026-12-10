/// @file transports.hpp
/// @brief In-memory HttpTransports for testing the clients without a network.

#pragma once

#include "spc/http_client.hpp"

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace spc::test {

/// Records every path and answers with `responses` in order, then fails.
class RecordingTransport final : public HttpTransport {
public:
	mutable std::vector<std::string> requests;
	std::vector<HttpResponse> responses;

	[[nodiscard]] Result<HttpResponse> get(std::string_view path) const override {
		requests.emplace_back(path);
		if (requests.size() > responses.size()) {
			return std::unexpected(Error::network("no response queued"));
		}
		return responses[requests.size() - 1];
	}
};

/// Answers every request with the same body and counts them.
class FixedTransport final : public HttpTransport {
public:
	explicit FixedTransport(std::string body) : body_(std::move(body)) {}

	mutable std::int32_t calls = 0;

	[[nodiscard]] Result<HttpResponse> get(std::string_view /*path*/) const override {
		++calls;
		return HttpResponse{200, body_, {}};
	}

private:
	std::string body_;
};

} // namespace spc::test
