#include "spc/http_client.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <curl/curl.h>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

// 7.85 added CURLOPT_PROTOCOLS_STR; before 7.86, curl/header.h lacked extern "C".
#if !CURL_AT_LEAST_VERSION(7, 86, 0)
#error "spc-cpp needs libcurl 7.86.0 or newer"
#endif

namespace spc {

namespace {

/// Idle handles kept for reuse. More can be open at once; extras are closed
/// when their request finishes.
constexpr std::size_t kMaxIdleHandles = 8;

/// What `config()` reports on a moved-from client.
const ClientConfig kMovedFromConfig{};

/// Collects the body up to a ceiling. Returning a short count from the write
/// callback makes libcurl abort with CURLE_WRITE_ERROR.
struct BodySink {
	CURL* curl{nullptr};
	std::string body;
	std::size_t limit{0};
	bool started{false};
	bool overflowed{false};
	bool failed{false};
};

/// Whether the response being received announces an identity body over
/// `limit`. An encoded Content-Length says nothing about the decoded size, so
/// those bodies are left to the running count.
bool announces_more_than(CURL* curl, std::size_t limit) noexcept {
	curl_off_t length = -1;
	if (curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &length) != CURLE_OK ||
		length < 0) {
		return false;
	}
	curl_header* encoding = nullptr;
	if (curl_easy_header(curl, "Content-Encoding", 0, CURLH_HEADER, -1, &encoding) == CURLHE_OK) {
		return false;
	}
	return static_cast<std::uint64_t>(length) > static_cast<std::uint64_t>(limit);
}

// libcurl is C, so no exception may leave this callback. It sees only the
// final response: libcurl drops the bodies of redirects it follows, which is
// why the early size check lives here and not in CURLOPT_MAXFILESIZE.
std::size_t write_body(char* data, std::size_t size, std::size_t count, void* user) noexcept {
	BodySink* sink = static_cast<BodySink*>(user);
	const std::size_t chunk = size * count;
	if (!sink->started) {
		sink->started = true;
		if (sink->limit > 0 && announces_more_than(sink->curl, sink->limit)) {
			sink->overflowed = true;
			return 0;
		}
	}
	if (sink->limit > 0 && chunk > sink->limit - sink->body.size()) {
		sink->overflowed = true;
		return 0;
	}
	try {
		sink->body.append(data, chunk);
	} catch (...) {
		sink->failed = true;
		return 0;
	}
	return chunk;
}

/// Whether libcurl fetches `url` over TLS. It ignores the scheme's case and
/// takes one to three slashes after it, so this matches the first slash only.
bool is_https_url(std::string_view url) {
	return url.size() >= 7 && curl_strnequal(url.data(), "https:/", 7) != 0;
}

/// Whether `path` names its own HTTP(S) scheme, by the same rule as libcurl;
/// otherwise a one-slash "https:/host" would be appended to a plaintext base.
bool is_absolute_url(std::string_view path) {
	return (path.size() >= 6 && curl_strnequal(path.data(), "http:/", 6) != 0) ||
		   is_https_url(path);
}

/// Whether `value` contains bytes forbidden in an HTTP field value (RFC 9110):
/// NUL, CR, LF, other C0 controls outside HTAB, or DEL. libcurl writes
/// CURLOPT_USERAGENT straight into the request header.
bool has_invalid_header_bytes(std::string_view value) noexcept {
	return std::ranges::any_of(value, [](char c) {
		const unsigned char ch = static_cast<unsigned char>(c);
		return (ch < 0x20U && ch != '\t') || ch == 0x7FU;
	});
}

/// Whether CURLE_UNSUPPORTED_PROTOCOL for a request to `url` means no attempt
/// can succeed: a refused redirect, which leaves the effective URL at the
/// refused target, or https on a libcurl without TLS. libcurl also reports a
/// reply that is not HTTP this way, and that can pass next time. The status
/// cannot tell them apart: it keeps the 3xx of any redirect followed before.
bool is_unsupported_scheme(CURL* curl, std::string_view url) {
	const char* effective = nullptr;
	if (curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &effective) != CURLE_OK ||
		effective == nullptr) {
		return true;
	}
	const std::string_view target{effective};
	if (is_https_url(url) ? !is_https_url(target) : !is_absolute_url(target)) {
		return true;
	}
	return is_https_url(target) &&
		   (curl_version_info(CURLVERSION_NOW)->features & CURL_VERSION_SSL) == 0;
}

/// libcurl's process-wide state. Each client holds a shared reference, so the
/// global cleanup runs only after the last handle is gone, whatever order
/// static objects are destroyed in.
class CurlRuntime {
public:
	CurlRuntime() : status_(curl_global_init(CURL_GLOBAL_DEFAULT)) {}
	~CurlRuntime() {
		if (status_ == CURLE_OK) {
			curl_global_cleanup();
		}
	}
	CurlRuntime(const CurlRuntime&) = delete;
	CurlRuntime& operator=(const CurlRuntime&) = delete;
	CurlRuntime(CurlRuntime&&) = delete;
	CurlRuntime& operator=(CurlRuntime&&) = delete;

	[[nodiscard]] CURLcode status() const noexcept { return status_; }

private:
	CURLcode status_;
};

std::shared_ptr<const CurlRuntime> curl_runtime() {
	static const std::shared_ptr<const CurlRuntime> runtime = std::make_shared<const CurlRuntime>();
	return runtime;
}

/// One easy handle and the error buffer libcurl writes into. They are pooled
/// together, so the buffer lives as long as the handle.
struct Connection {
	CURL* curl{curl_easy_init()};
	std::array<char, CURL_ERROR_SIZE> errors{};

	Connection() = default;
	~Connection() {
		if (curl != nullptr) {
			curl_easy_cleanup(curl);
		}
	}
	Connection(const Connection&) = delete;
	Connection& operator=(const Connection&) = delete;
	Connection(Connection&&) = delete;
	Connection& operator=(Connection&&) = delete;
};

/// The final response's headers. Redirect hops, 1xx responses, and trailers
/// are left out.
std::vector<std::pair<std::string, std::string>> final_headers(CURL* curl) {
	std::vector<std::pair<std::string, std::string>> headers;
	curl_header* previous = nullptr;
	while (curl_header* header = curl_easy_nextheader(curl, CURLH_HEADER, -1, previous)) {
		headers.emplace_back(header->name, header->value);
		previous = header;
	}
	return headers;
}

Result<HttpResponse> perform(Connection& connection, const std::string& url,
							 const ClientConfig& config) {
	CURL* curl = connection.curl;
	curl_easy_reset(curl);
	connection.errors.fill('\0');

	if (config.timeout.count() < 0 ||
		config.timeout.count() > (std::numeric_limits<int>::max)() / 1000 ||
		curl_easy_setopt(curl, CURLOPT_TIMEOUT, static_cast<long>(config.timeout.count())) !=
			CURLE_OK) {
		return std::unexpected(
			Error::invalid_request("ClientConfig::timeout is outside libcurl's supported range"));
	}

	// An https request stays on https: anyone on the path could alter a
	// response fetched over an http redirect.
	const char* const redirects = is_https_url(url) ? "https" : "http,https";

	// Refuse to send anything unless the restrictions actually took effect;
	// an older runtime libcurl rejects CURLOPT_PROTOCOLS_STR and would then
	// happily read file:// URLs.
	const long verify = config.verify_ssl ? 1L : 0L;
	CURLcode set = curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
	if (set == CURLE_OK) {
		set = curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
	}
	if (set == CURLE_OK) {
		set = curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, redirects);
	}
	if (set == CURLE_OK) {
		set = curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, verify);
	}
	if (set == CURLE_OK) {
		set = curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, verify * 2L);
	}
	if (set == CURLE_OK) {
		set = curl_easy_setopt(curl, CURLOPT_USERAGENT, config.user_agent.c_str());
	}
	// A rejected option, such as a URL or User-Agent over libcurl's length
	// limit, is rejected again on every attempt, so it is not a retryable
	// NetworkError.
	if (set == CURLE_OUT_OF_MEMORY) {
		return std::unexpected(Error::parse("out of memory while configuring the request"));
	}
	if (set != CURLE_OK) {
		return std::unexpected(
			Error::invalid_request(std::string{"libcurl rejected a required transport option: "} +
								   curl_easy_strerror(set)));
	}

	BodySink sink;
	sink.curl = curl;
	sink.limit = config.max_response_bytes;
	curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, connection.errors.data());
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &write_body);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");

	const CURLcode rc = curl_easy_perform(curl);
	// Not a NetworkError: retrying would download the same body again.
	if (sink.overflowed) {
		return std::unexpected(
			Error::invalid_request("response exceeded ClientConfig::max_response_bytes"));
	}
	if (sink.failed) {
		return std::unexpected(Error::parse("out of memory while reading the response"));
	}
	if (rc != CURLE_OK) {
		std::string message =
			connection.errors.front() != '\0' ? connection.errors.data() : curl_easy_strerror(rc);
		// These fail the same way on every attempt, so they are not NetworkError,
		// which with_retry repeats.
		if ((rc == CURLE_UNSUPPORTED_PROTOCOL && is_unsupported_scheme(curl, url)) ||
			rc == CURLE_URL_MALFORMAT) {
			return std::unexpected(Error::invalid_request(std::move(message)));
		}
		if (rc == CURLE_TOO_MANY_REDIRECTS) {
			return std::unexpected(Error::server(std::move(message)));
		}
		if (rc == CURLE_OUT_OF_MEMORY) {
			return std::unexpected(Error::parse(std::move(message)));
		}
		return std::unexpected(Error::network(std::move(message)));
	}

	long status = 0;
	if (curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status) != CURLE_OK) {
		return std::unexpected(Error::network("libcurl did not report a status code"));
	}
	return HttpResponse{
		static_cast<std::int16_t>(status),
		std::move(sink.body),
		final_headers(curl),
	};
}

} // namespace

struct HttpClient::Impl {
	// First member, so it is destroyed last.
	std::shared_ptr<const CurlRuntime> runtime{curl_runtime()};
	ClientConfig config;
	std::mutex mutex;
	std::vector<std::unique_ptr<Connection>> idle; // guarded by mutex

	explicit Impl(ClientConfig cfg) : config(std::move(cfg)) { idle.reserve(kMaxIdleHandles); }

	/// An idle connection, or a new one. Never waits for other requests.
	std::unique_ptr<Connection> checkout() {
		{
			const std::lock_guard<std::mutex> lock(mutex);
			if (!idle.empty()) {
				std::unique_ptr<Connection> connection = std::move(idle.back());
				idle.pop_back();
				return connection;
			}
		}
		return std::make_unique<Connection>();
	}

	/// Keep the connection for reuse, or close it when the pool is full.
	void checkin(std::unique_ptr<Connection> connection) {
		const std::lock_guard<std::mutex> lock(mutex);
		if (idle.size() < kMaxIdleHandles) {
			idle.push_back(std::move(connection)); // capacity is reserved
		}
	}
};

HttpClient::HttpClient(ClientConfig config) : impl_(std::make_unique<Impl>(std::move(config))) {}

HttpClient::~HttpClient() = default;
HttpClient::HttpClient(HttpClient&&) noexcept = default;
HttpClient& HttpClient::operator=(HttpClient&&) noexcept = default;

Result<HttpResponse> HttpClient::get(std::string_view path) const {
	if (impl_ == nullptr) {
		return std::unexpected(Error::invalid_request("HttpClient was moved from"));
	}
	Impl& impl = *impl_;
	if (impl.runtime->status() != CURLE_OK) {
		return std::unexpected(Error::network(curl_easy_strerror(impl.runtime->status())));
	}
	if (has_invalid_header_bytes(impl.config.user_agent)) {
		return std::unexpected(
			Error::invalid_request("ClientConfig::user_agent must not contain control characters"));
	}
	const std::string url =
		is_absolute_url(path) ? std::string{path} : impl.config.base_url + std::string{path};
	if (url.find('\0') != std::string::npos) {
		return std::unexpected(Error::invalid_request("URL must not contain NUL bytes"));
	}
	if (!is_absolute_url(url)) {
		return std::unexpected(Error::invalid_request(
			"URL must use http:// or https:// (set ClientConfig::base_url for relative paths)"));
	}
	std::unique_ptr<Connection> connection = impl.checkout();
	if (connection->curl == nullptr) {
		return std::unexpected(Error::network("curl_easy_init failed"));
	}
	Result<HttpResponse> response = perform(*connection, url, impl.config);
	impl.checkin(std::move(connection));
	return response;
}

const ClientConfig& HttpClient::config() const noexcept {
	if (impl_ == nullptr) {
		return kMovedFromConfig;
	}
	return impl_->config;
}

} // namespace spc
