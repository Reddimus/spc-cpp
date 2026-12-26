/// @file http_client.hpp
/// @brief The GET transport used by every client.

#pragma once

#include "spc/error.hpp"
#include "spc/version.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace spc {

/// An HTTP response. Any status code is a successful transfer; the clients
/// decide what a non-200 status means.
struct HttpResponse {
	std::int16_t status_code{0}; ///< e.g. 200 or 404
	std::string body;			 ///< decompressed, usually JSON
	/// Headers of the final response, after redirects.
	std::vector<std::pair<std::string, std::string>> headers;
};

/// HttpClient settings. SPC, NOAA ArcGIS, and IEM are all unauthenticated.
struct ClientConfig {
	/// Prefix for relative paths. Leave empty to pass absolute URLs, which is
	/// what the SDK's clients do.
	std::string base_url;
	/// Sent with every request. Name your app and a contact, e.g.
	/// "myapp/1.0 (you@example.com)", so the services can reach you. Control
	/// characters (such as CR, LF, or NUL) fail before sending with
	/// `ErrorCode::InvalidRequest`.
	std::string user_agent{"spc-cpp/" SPC_VERSION_STRING " (contact@predictioncast.ai)"};
	/// Transfer deadline: 0 (unlimited) through INT_MAX / 1000 seconds, for all
	/// supported libcurl versions. Invalid values fail before sending.
	std::chrono::seconds timeout{15};
	bool verify_ssl{true}; ///< false skips TLS certificate and host checks; for testing only
	/// Largest decoded body accepted from the final response; 0 means no
	/// limit. Bodies are held in memory and parsed whole, and an IEM date
	/// range can be arbitrarily large. A bigger response fails with
	/// `ErrorCode::InvalidRequest` and is not retried. `ArcGISClient` applies
	/// the same limit to the pages of one call together. Parsing briefly needs
	/// about 10 times the body in memory for SPC and IEM data, and up to about
	/// 35 times for a body of small numbers; lower the limit to fit.
	std::size_t max_response_bytes{64UL * 1024UL * 1024UL};
};

/// The GET interface the clients use. Implement it to supply your own
/// network stack or canned test responses. One transport may be shared by
/// several clients and threads, so `get` must be safe to call concurrently.
/// Report failures as an `Error`: a std::exception thrown from `get` reaches
/// the client's caller as `ErrorCode::ParseError`, and any other propagates.
class HttpTransport {
public:
	virtual ~HttpTransport() = default;

	/// Fetch `path`, an absolute URL when a client calls. Return any HTTP
	/// status as a response; return an Error only when no response arrived.
	[[nodiscard]] virtual Result<HttpResponse> get(std::string_view path) const = 0;

protected:
	///@{
	/// Protected so only a derived transport is copied or moved, never sliced.
	HttpTransport() = default;
	HttpTransport(const HttpTransport&) = default;
	HttpTransport& operator=(const HttpTransport&) = default;
	HttpTransport(HttpTransport&&) = default;
	HttpTransport& operator=(HttpTransport&&) = default;
	///@}
};

/// libcurl-backed transport. Follows redirects, accepts compressed bodies,
/// and speaks only http and https. An https request follows only https
/// redirects, so its response never arrives over plaintext.
///
/// Thread-safe: concurrent `get` calls each use their own pooled libcurl
/// handle, and handles are reused so connections stay open between requests.
class HttpClient final : public HttpTransport {
public:
	/// Nothing is sent until `get`; a bad `config` fails there.
	explicit HttpClient(ClientConfig config = {});
	~HttpClient() override;

	///@{
	/// A moved-from client fails every `get` with `ErrorCode::InvalidRequest`.
	HttpClient(HttpClient&&) noexcept;
	HttpClient& operator=(HttpClient&&) noexcept;
	///@}
	HttpClient(const HttpClient&) = delete;
	HttpClient& operator=(const HttpClient&) = delete;

	/// Absolute HTTP and HTTPS URLs use case-insensitive schemes and bypass
	/// `config().base_url`; other inputs are appended to it. If the resulting
	/// URL does not use HTTP or HTTPS (for example, a relative path with an
	/// empty `base_url`), `get` returns `ErrorCode::InvalidRequest` without
	/// contacting the network. Transfers and redirects permit only HTTP and
	/// HTTPS, and an HTTPS request refuses a redirect to HTTP.
	[[nodiscard]] Result<HttpResponse> get(std::string_view path) const override;

	/// The settings this client was built with; defaults on a moved-from client.
	[[nodiscard]] const ClientConfig& config() const noexcept;

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

} // namespace spc
