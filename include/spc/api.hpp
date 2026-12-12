/// @file api.hpp
/// @brief The SPC clients: ArcGIS (primary), static feeds (fallback), and the
/// IEM archive.
///
/// Every method returns `Result<T>` and never throws for network or data
/// errors. A std::exception raised inside a call, std::bad_alloc included,
/// comes back as `ErrorCode::ParseError`; any other exception, which only a
/// custom transport can throw, propagates. Clients are move-only; a moved-from
/// client may only be assigned to or destroyed. A client is safe to use from
/// several threads when its transport is; the default `HttpClient` is.

#pragma once

#include "spc/error.hpp"
#include "spc/http_client.hpp"
#include "spc/models/convective.hpp"
#include "spc/models/fire_weather.hpp"
#include "spc/models/mesoscale.hpp"
#include "spc/models/outlook.hpp"
#include "spc/models/storm_report.hpp"
#include "spc/models/watch.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace spc {

/// SPC archive filenames use scheduled UTC cycles, not the actual issue minute.
enum class Day48Cycle : std::uint16_t {
	Daily,				///< Original, undivided daily archive.
	Initial0900 = 900,	///< Initial outlook in daylight saving time.
	Initial1000 = 1000, ///< Initial outlook in standard time.
	Update2130 = 2130,	///< Afternoon update.
};

/// SPC's static GeoJSON files on www.spc.noaa.gov.
///
/// A missing live product returns `FeedUnavailable`; a missing archive returns `NotFound`.
class StaticFeedClient {
public:
	/// Send requests through a new HttpClient built from `config`.
	explicit StaticFeedClient(ClientConfig config = {});
	/// Use `transport` for every request; nullptr means a default HttpClient.
	explicit StaticFeedClient(std::shared_ptr<HttpTransport> transport);
	~StaticFeedClient();
	///@{
	/// A moved-from client may only be assigned to or destroyed.
	StaticFeedClient(StaticFeedClient&&) noexcept;
	StaticFeedClient& operator=(StaticFeedClient&&) noexcept;
	///@}
	StaticFeedClient(const StaticFeedClient&) = delete;
	StaticFeedClient& operator=(const StaticFeedClient&) = delete;

	/// Categorical outlook for day 1, 2, or 3.
	[[nodiscard]] Result<CategoricalOutlookPayload> day_categorical(std::int32_t day) const;

	/// Hole-aware categorical map for day 1, 2, or 3. See `parse_categorical_map`.
	[[nodiscard]] Result<CategoricalMap> day_categorical_map(std::int32_t day) const;

	/// Probabilistic outlook: "tornado", "hail", or "wind" on days 1 and 2;
	/// "severe" (or "any") on day 3.
	[[nodiscard]] Result<ProbOutlookPayload> day_probabilistic(std::int32_t day,
															   std::string_view hazard) const;

	/// Day 4-8 severe probability, `day` 4 to 8.
	///
	/// Checks the requested 12Z-to-12Z period and a single issue time, even on
	/// quiet days. Missing or inconsistent data, future issues and issues at
	/// least 24 hours old by the system clock return `ParseError`.
	/// Use `parse_day4_8` for saved files.
	[[nodiscard]] Result<Day48OutlookPayload> day4_8(std::int32_t day) const;

	/// Hole-aware probability map with the same freshness checks as `day4_8`.
	/// Preserves forecast times even when no contours were drawn.
	/// Use `parse_day4_8_map` for saved files.
	[[nodiscard]] Result<Day48Map> day4_8_map(std::int32_t day) const;

	/// Fetch one historical file by UTC issue date, never falling back to live data.
	/// Checks the date and forecast period, not age. For timed files, ISSUE must be
	/// before 12Z for an initial outlook or at/after 12Z for an update. The header
	/// alone cannot distinguish the two morning schedules.
	[[nodiscard]] Result<Day48Map>
	archived_day4_8_map(std::int32_t day, std::chrono::year_month_day date, Day48Cycle cycle) const;

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

/// Parameters for a raw ArcGIS layer `query`. The client percent-encodes each
/// value.
struct QueryParams {
	std::string where{"1=1"};  ///< SQL WHERE clause on the layer's fields; "1=1" is all
	std::string geometry;	   ///< optional spatial filter (Esri JSON)
	std::string geometry_type; ///< Esri type of `geometry`, such as "esriGeometryEnvelope"
	/// How a feature must relate to `geometry`; sent only with it.
	std::string spatial_rel{"esriSpatialRelIntersects"};
	std::string out_fields{"*"}; ///< comma-separated field names; "*" is all
	/// e.g. "objectid", which keeps pages stable while paging. Empty omits it.
	std::string order_by_fields;
	bool return_geometry{true}; ///< false returns attributes only
	std::string f{"json"};		///< "json" (Esri), "pjson", or "geojson"
};

/// The NOAA MapServers `ArcGISClient::query_layer` can reach.
enum class ArcGISService : std::uint8_t {
	Outlooks,			  ///< outlooks/SPC_wx_outlks
	FireWeather,		  ///< fire_weather/SPC_firewx
	MesoscaleDiscussions, ///< outlooks/spc_mesoscale_discussion
};

/// SPC products from NOAA's ArcGIS MapServers (mapservices.weather.noaa.gov).
///
/// An empty product is a successful, empty payload. Queries page through
/// results automatically, and a transient ArcGIS error sent with HTTP 200 is
/// retried like the same HTTP status, one page at a time.
///
/// The server decides how many pages a query has, so a call is bounded as a
/// whole. Its pages, across every layer it reads, may total
/// `ClientConfig::max_response_bytes` (64 MiB when the transport is not an
/// `HttpClient`) and add one million projected points; past either the call
/// fails with `InvalidRequest` or `ParseError`. The first response counts
/// toward the total but is never refused by it: one response is the
/// transport's to bound.
class ArcGISClient {
public:
	/// Send requests through a new HttpClient built from `config`.
	explicit ArcGISClient(ClientConfig config = {});
	/// Use `transport` for every request; nullptr means a default HttpClient.
	explicit ArcGISClient(std::shared_ptr<HttpTransport> transport);
	~ArcGISClient();
	///@{
	/// A moved-from client may only be assigned to or destroyed.
	ArcGISClient(ArcGISClient&&) noexcept;
	ArcGISClient& operator=(ArcGISClient&&) noexcept;
	///@}
	ArcGISClient(const ArcGISClient&) = delete;
	ArcGISClient& operator=(const ArcGISClient&) = delete;

	/// Categorical outlook for day 1, 2, or 3.
	[[nodiscard]] Result<CategoricalOutlookPayload> query_categorical(std::int32_t day) const;

	/// Hole-aware categorical map for day 1, 2, or 3. See `parse_categorical_map`.
	[[nodiscard]] Result<CategoricalMap> query_categorical_map(std::int32_t day) const;

	/// Probabilistic outlook: "tornado", "hail", or "wind" on days 1 and 2;
	/// "severe" (or "any") on day 3.
	[[nodiscard]] Result<ProbOutlookPayload> query_probabilistic(std::int32_t day,
																 std::string_view hazard) const;

	/// Conditional intensity, with the same day and hazard rules as
	/// `query_probabilistic`.
	[[nodiscard]] Result<ConditionalIntensityPayload>
	query_conditional_intensity(std::int32_t day, std::string_view hazard) const;

	/// Day 4-8 severe probability, `day` 4 to 8.
	[[nodiscard]] Result<Day48OutlookPayload> query_day4_8(std::int32_t day) const;

	/// Fire weather for day 1 to 8, merging the day's two layers (see
	/// `FireWeatherLayer`). If either layer fails, the whole call fails; use
	/// `query_layer` to read one layer on its own.
	[[nodiscard]] Result<FireWeatherPayload> query_fire_weather(std::int32_t day) const;

	/// Active mesoscale discussions; empty when none are active.
	[[nodiscard]] Result<MesoscalePayload> query_active_md() const;

	/// Any layer on one of the three MapServers. Returns each page's raw body;
	/// the call's byte limit bounds what they hold together.
	[[nodiscard]] Result<std::vector<std::string>>
	query_layer(ArcGISService service, std::int32_t layer_id, const QueryParams& params) const;

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

/// SPC watches and Local Storm Reports from the Iowa Environmental Mesonet
/// (mesonet.agron.iastate.edu), a free service run as a courtesy.
///
/// Requests are rate limited (2 burst, then 1 per second, waiting at most
/// 5 s) and retried with a slower backoff.
class ArchiveClient {
public:
	/// Send requests through a new HttpClient built from `config`.
	explicit ArchiveClient(ClientConfig config = {});
	/// Use `transport` for every request; nullptr means a default HttpClient.
	explicit ArchiveClient(std::shared_ptr<HttpTransport> transport);
	~ArchiveClient();
	///@{
	/// A moved-from client may only be assigned to or destroyed.
	ArchiveClient(ArchiveClient&&) noexcept;
	ArchiveClient& operator=(ArchiveClient&&) noexcept;
	///@}
	ArchiveClient(const ArchiveClient&) = delete;
	ArchiveClient& operator=(const ArchiveClient&) = delete;

	/// Watches in effect now, or at `timestamp` ("YYYYMMDDHHMM", UTC).
	[[nodiscard]] Result<WatchPayload> watches(std::string_view timestamp = {}) const;

	/// Storm reports between two ISO 8601 times such as "2024-04-26T12:00Z",
	/// optionally for one NWS office such as "ICT".
	[[nodiscard]] Result<StormReportPayload> storm_reports(std::string_view start_iso,
														   std::string_view end_iso,
														   std::string_view wfo = {}) const;

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

} // namespace spc
