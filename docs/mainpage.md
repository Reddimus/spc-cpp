# spc-cpp API reference

spc-cpp is a C++23 client for NOAA Storm Prediction Center data: convective and fire-weather outlooks, mesoscale discussions, watches, and local storm reports. The [README](https://github.com/Reddimus/spc-cpp#readme) covers installing, a quick start, and examples.

Include `spc/spc.hpp` for everything, then start here:

- **Clients:** `spc::ArcGISClient` (primary), `spc::StaticFeedClient` (fallback), and `spc::ArchiveClient` (IEM watches and storm reports).
- **Results:** every call returns `spc::Result`. On failure, `spc::Error::code` says what went wrong.
- **Payloads:** `spc::CategoricalOutlookPayload`, `spc::ProbOutlookPayload`, `spc::Day48OutlookPayload`, `spc::ConditionalIntensityPayload`, `spc::FireWeatherPayload`, `spc::MesoscalePayload`, `spc::WatchPayload`, and `spc::StormReportPayload`.
- **Areas:** `spc::point_in_feature` tests whether a point lies in any of a feature's rings.
- **Offline parsing:** `spc::parse_categorical` and the other `parse_*` functions read saved GeoJSON or Esri JSON.
- **Transport:** `spc::ClientConfig` sets the user agent, timeout, and size cap. Implement `spc::HttpTransport` to use your own HTTP stack.
