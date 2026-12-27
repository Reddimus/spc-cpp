# Changelog

All notable changes to **spc-cpp** are recorded here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project
uses [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Changed

- `make test` runs CTest cases in parallel. Set `NPROC=1` on the make
  command line to run them serially. Both `make test` and `make coverage`
  fail if CTest finds no tests. Default builds skip unused GoogleMock targets.
- The Homebrew tap, vcpkg registry and stable C++ starter now use v0.4.28.

### Documentation

- Add separate build and test instructions for native Windows 11 x64 and
  Ubuntu 24.04 or 26.04 on WSL 2 in `CONTRIBUTING.md`.

## [0.4.28] - 2026-12-26

### Security

- `HttpClient::get` rejects `ClientConfig::user_agent` values containing HTTP
  control characters (including CR, LF, NUL, and DEL) with
  `ErrorCode::InvalidRequest` before sending, preventing HTTP header injection
  and silent NUL truncation, and checks `CURLOPT_USERAGENT` for libcurl option
  failures (such as inputs over 8 MB or allocation failures).

### Fixed

- `parse_categorical_map` and `StaticFeedClient::day_categorical_map` reject a
  contradictory `DN 0` feature carrying a convective risk `LABEL` (such as
  `"SLGT"` or `"HIGH"`) with an empty `GeometryCollection` as `ParseError`,
  instead of treating it as a quiet-day placeholder.

## [0.4.27] - 2026-12-16

### Changed

- The Homebrew tap, vcpkg registry and stable C++ starter now use v0.4.27.

### Fixed

- `parse_categorical_map` and `StaticFeedClient::day_categorical_map` return an
  empty, dated map when SPC forecasts no thunderstorms, instead of a `ParseError`
  for the feed's "No Thunderstorms Forecast" placeholder.
- `ArcGISClient::query_layer` returns `InvalidRequest` for an `ArcGISService`
  value outside the enum instead of querying the Outlooks MapServer.

## [0.4.26] - 2026-12-13

### Added

- Opt-in Clang `libFuzzer` targets (`SPC_BUILD_FUZZERS=ON`) for the ArcGIS/GeoJSON,
  `CategoricalMap`, and Day 4–8 parsers, paired with a compact seed corpus in
  `tests/fuzz/corpus/` replayed deterministically in CTest and CI.
- Deterministic seeded SplitMix64 property tests in `tests/test_geometry.cpp`
  covering shifted/scaled polygons, winding reversal, bounding-box exclusion,
  degenerate/collinear rings, hole exclusion, and island inclusion.

### Changed

- `SPC_ENABLE_SANITIZERS=ON` now passes `-fno-sanitize-recover=all` so sanitizer
  diagnostics fail immediately, and CI enables strict `ASAN_OPTIONS` alongside
  `UBSAN_OPTIONS` plus a Clang 19 libFuzzer corpus replay check.
- The Homebrew tap, vcpkg registry and stable C++ starter now use v0.4.26.

## [0.4.25] - 2026-12-12

### Changed

- The Homebrew tap, vcpkg registry and stable C++ starter now use v0.4.25.
  Homebrew includes `spc-static-feed` and its offline Day 4 example.

### Fixed

- `StaticFeedClient::day4_8` uses [SPC's new URLs](https://www.spc.noaa.gov/gis/)
  and returns `ParseError` for stale or unverifiable outlooks, even on quiet
  days. Use `parse_day4_8` for saved files. On v0.4.24 and earlier, use
  `ArcGISClient::query_day4_8` to avoid expired data from the retired URLs.

### Added

- Release archives include `spc-static-feed` and a saved Day 4 map. Verify
  the archives with `provenance.jsonl` and `SHA256SUMS`. Run `spc-static-feed`
  for live Days 1–8 over Wichita, append `--compare` for two archived outlooks
  or pass `day4.geojson` to check Tulsa offline.
- Look up the highest Day 4–8 severe probability contour at a point with
  `StaticFeedClient::day4_8_map` or `parse_day4_8_map` for saved SPC GeoJSON.
  Both exclude holes and keep forecast times even when no areas were drawn.
- Compare two SPC forecasts for the same period with `archived_day4_8_map`
  and `Day48Map::compare_at`. `quiet_reason()` distinguishes low potential
  from low predictability when SPC draws no contours.
- Download a [prebuilt preview](https://reddimus.github.io/spc-cpp/#starter-zip)
  without signing in. The [source preview](https://reddimus.github.io/spc-cpp/spc-preview.zip)
  builds `spc-static-feed` as `myapp` against the deployed `main` SDK.
- Keep the same Day 4–8 preview as `main` advances with pinned archives or
  `cmake/spc-preview.cmake`. `tools/verify_download.py` checks the filename
  and digest against the build attestation for a specific commit.
- Build the C++ starter ZIP without Git or vcpkg. It uses system libcurl on
  macOS and Linux and builds libcurl with Schannel on Windows. Existing
  projects can use the same SHA-512-pinned `spc.cmake` or vcpkg manifest.

## [0.4.24] - 2026-12-11

### Added

- Native ARM64 downloads for Ubuntu 24.04 and Windows include the C++ SDK,
  `spc-outlook` and the saved example.

### Changed

- The Windows command now runs without installing the Visual C++ Redistributable
  or copying DLLs. The C++ SDK still uses the standard dynamic vcpkg triplet.

## [0.4.23] - 2026-12-11

### Added

- `spc-outlook --guide` keeps your coordinates while you correct a file path,
  retry a download or inspect a saved map. It shows the time since issue when
  known. If the download fails or the outlook has expired, choosing a saved
  map shows a warning and exits `1`.

### Changed

- Source builds and FetchContent now work with CMake 3.28, included in Ubuntu
  24.04. Before CMake 3.31, the build uses Glaze's pinned headers directly.

## [0.4.22] - 2026-12-11

### Added

- `spc-outlook --guide` prompts for a saved map or NOAA day and coordinates,
  then shows the issue time and explains the highest match. Existing commands
  keep their output and offer recovery steps on file or download errors.

## [0.4.21] - 2026-12-11

### Added

- Download the Windows x64 SDK and `spc-outlook` together. The ZIP includes
  curl, zlib and the saved example. Use the x64 Visual C++ v14 Redistributable.
- Install the prebuilt macOS command and C++ SDK with Homebrew from this repository.

### Documentation

- Pause or scrub the four-map tour, or read the captioned maps individually.

## [0.4.20] - 2026-12-11

### Added

- `CategoricalMap` reads Day 1–3 GeoJSON from ArcGIS, static feeds or a saved
  file. It excludes holes, orders matches from `TSTM` to `HIGH` and checks UTC
  validity. Existing parsers and `point_in_feature` still use outer rings only.
- `spc-outlook` checks a point without writing C++. Build with `-DSPC_BUILD_CLI=ON`.
  Release archives for Ubuntu 24.04 x86-64 and macOS 13.4+ (universal) include
  the command, a saved outlook and the CMake SDK. Compare the archive's SHA-256
  with `SHA256SUMS`, extract it and run `bin/spc-outlook -97.34 37.69 --file sample.geojson`
  inside the folder. The saved Wichita example prints `Matches: ENH`.

### Documentation

- The API reference opens on the README, diagrams included, and shows the six
  examples with their calls linked. Each release from 0.4.19 on keeps its own
  copy at `https://reddimus.github.io/spc-cpp/<tag>/`.
- The map example shows why Wichita matches only `ENH` with the new API. The demo
  animation is opt-in, and new release pages link to their own source and examples.

## [0.4.19] - 2026-12-10

### Fixed

- A geometry whose Esri `rings` hold no polygon, such as `[null]`, `[[]]`, or
  only a hole, uses the GeoJSON `coordinates` beside it, as `null` and `[]`
  already did (#82).
- An Esri ring with an unreadable point is dropped, as a GeoJSON ring already
  was, and the rest of the payload is kept. It used to fail the whole payload
  (#86).
- An Esri `wkid` or `latestWkid` given as a numeric string, such as `"4326"`,
  is read like the number. It used to fail as unsupported (#83).
- Fire weather treats upper-case `DN` 0 as no risk, as it does lower-case `dn`
  0. SPC's static fire-weather files mark "No Areas" this way (#85).
- A categorical band named only by an upper-case `DN` string, such as
  `"SLGT"`, is kept, as lower-case `dn` already was (#87).
- `make coverage` works with lcov 2.0 and GCC 15. It now reports on `src/` and
  `include/` only, leaving out the test files that lcov rejected (#88).

### Documentation

- An API reference built from the headers is published at
  <https://reddimus.github.io/spc-cpp/>, and CI fails when a public symbol is
  undocumented. Payload fields now give their units, ranges, and time format.

## [0.4.18] - 2026-12-03

### Fixed

- `ArcGISClient::query_categorical` and `query_probabilistic` share one
  projection budget across every page of a call, as the other paged queries
  do. Since 0.4.17 they read Esri rings, and each page got its own
  one-million-point budget.

### Documentation

- `StaticFeedClient::day4_8` notes that SPC sometimes leaves the previous
  day's Day 4-8 files up, so callers should check `issued_at`.

## [0.4.17] - 2026-12-03

### Fixed

- A watch, mesoscale discussion, Day 4-8, conditional-intensity, or
  fire-weather geometry with GeoJSON `coordinates` and a null, empty, or
  non-array `rings` keeps its polygon. It used to be read as Esri and come back
  with no rings, so watches and discussions lost their area and the other
  features were dropped (#77).
- Those parsers read Esri `attributes` when `properties` is present but not an
  object, such as `null`, instead of skipping the feature.
- `parse_categorical` and `parse_probabilistic` read Esri JSON, as every other
  outlook parser already did. They used to return no features for it, which
  looks the same as "no risk today". GeoJSON output is unchanged.
- Day 4-8 and Day 3-8 fire-weather areas without a probability are skipped
  before their geometry is read, so a malformed one no longer fails the whole
  payload or spends its projection budget.
- An Esri `spatialReference` of `{}` or all-null values names no reference: a
  geometry's defers to the collection's, and a collection's reads as degrees
  like a missing one. Both used to fail as unsupported.
- Upper-case `DN`, as the static SPC feeds spell it, names a categorical or
  fire-weather band when a feature has no label, as lower-case `dn` does.
- A storm report with no Point and only one of the `lon`/`lat` properties gets
  no location, (0, 0), instead of a made-up point such as (lon, 0).
- `HttpClient::get` returns `InvalidRequest` when libcurl refuses a request
  option, such as a URL over its 8 MB limit, and `ParseError` when libcurl runs
  out of memory. Both used to be a retryable `NetworkError`, so the same
  request was sent again with backoff.

### Changed

- Glaze, GoogleTest, and Google Benchmark are fetched as release archives
  pinned by SHA-256, so a moved tag cannot change what builds.
- The vcpkg baseline is the 2026.10.16 release, which builds curl 8.23.0 on
  Windows.
- `make lint` and `make format` require clang-format 18, the version CI uses.
  The tests for `tools/` moved from `make lint` to `make test-tools`, so the
  commit hook takes a fraction of a second.

### Documentation

- `ClientConfig::max_response_bytes` notes that parsing briefly needs about 10
  times the body in memory for SPC and IEM data.
- CONTRIBUTING runs `make tidy` in an Ubuntu container on macOS, since LLVM 18
  no longer builds against current macOS SDKs, and its layout diagram shows
  where Glaze is linked.
- The products GIF lists hail and wind reports as one legend entry; they were
  two entries drawn in the same colour.

## [0.4.16] - 2026-12-01

### Fixed

- A JSON number no `double` can hold, such as `1e999` or `1e-999`, reads as
  `null` instead of making every `parse_*` throw and every client call return
  `ParseError`. The rest of the payload is kept, as it already was for the same
  digits in a string (#74).
- A GeoJSON ring with a malformed point, such as `null`, `["-98","38"]`, or
  `[-98]`, is dropped instead of returned with that corner missing, which
  described a different polygon. Esri rings already reject such points.
- `HttpClient::get` returns a retryable `NetworkError` when a server's reply is
  not HTTP (libcurl's "Received HTTP/0.9" or an unsupported HTTP version). It
  used to return `InvalidRequest`, which is meant for refused redirects and
  unsupported schemes, and was never retried.
- `HttpClient::get` returns `ParseError`, as documented for allocation
  failures, when it runs out of memory while reading a body. It used to return
  a retryable `NetworkError`.
- `RateLimiter::reset()` is documented as restoring `initial_tokens`, which is
  what it does, rather than refilling the bucket.

## [0.4.15] - 2026-11-29

### Fixed

- `retry_after` trims surrounding CR/LF line endings as well as spaces and
  tabs so custom `HttpTransport` headers such as `"30\r\n"` honor the
  requested wait (#71).

## [0.4.14] - 2026-11-28

### Fixed

- `HttpClient::get` rejects URLs containing embedded NUL bytes with
  `ErrorCode::InvalidRequest` instead of truncating them at the first NUL before
  libcurl.
- Drop rings whose signed area overflows to non-finite values in both GeoJSON
  `parse_rings` and Esri `parse_esri_rings`.
- `point_in_polygon` returns `false` immediately for polygons with fewer than
  3 vertices, preventing 1-ULP edge asymmetries on 2-vertex segments from
  evaluating as inside.
- `Error::from_response` preserves non-ArcGIS JSON error bodies (such as API
  error messages without an ArcGIS `"error"` object) instead of dropping them
  to `"HTTP <status>"`.
- `calculate_retry_delay` clamps `initial_delay` to `max_delay` before applying
  jitter so attempt 1 respects `jitter_factor` consistently.

## [0.4.13] - 2026-11-28

### Changed

- Updated Glaze from 9.0.0 to 9.1.0 and Google Benchmark from 1.9.5 to 1.10.0.
- Simplified documentation and added architecture diagrams and visual examples.

### Fixed

- `HttpClient::get` now returns `ErrorCode::InvalidRequest` (not retryable
  `NetworkError`) when the joined URL has no `http://` or `https://` scheme,
  such as a relative path with an empty `base_url` (#66).

## [0.4.12] - 2026-11-26

### Fixed

- `parse_watches` reads Esri `attributes` like GeoJSON `properties`, as the other
  feature parsers do, instead of dropping every Esri-shaped watch (#62).

## [0.4.11] - 2026-11-23

### Fixed

- `parse_storm_reports` keeps a Point at exactly `(0, 0)` instead of replacing it
  with the `lon`/`lat` in the properties, which now stand in only when the Point
  is missing (#59).

## [0.4.10] - 2026-11-22

### Fixed

- Treat a present numeric `0` in `LABEL`/`label` (`normalized_probability`) and
  `magf` (`parse_storm_reports`) as zero instead of falling through to `dn` or
  `magnitude` (#52, #56).
- Drop empty and zero-area rings (fewer than 3 points, identical points, or
  collinear vertices) in both GeoJSON `parse_rings` and Esri `parse_esri_rings`
  so degenerate geometry does not bypass `!rings.empty()` (#53, #54).
- Map numeric and numeric-string `dn` codes (`2`=`TSTM`, `3`=`MRGL`, `4`=`SLGT`,
  `5`=`ENH`, `6`=`MDT`, `8`=`HIGH`) when `parse_categorical` falls back to `dn`
  (#55).

## [0.4.9] - 2026-11-21

### Fixed

- A numeric string must be wholly a number: `"5xyz"`, `"2.5in"`, or `"123abc"` reads
  as 0 instead of its leading digits, so a fire-weather `dn` of `"5xyz"` is no
  longer an ELEV band (#46).
- A twelve-digit SPC timestamp that names no real time, such as month 13 or
  February 30, is returned as sent instead of as an invalid ISO 8601 string (#49).

## [0.4.8] - 2026-11-20

### Security

- An HTTPS request no longer follows a redirect to plain HTTP; it fails with
  `InvalidRequest`.
- A one-slash URL such as `https:/host/x`, which libcurl fetches as absolute, is
  no longer appended to `ClientConfig::base_url` and sent to that host instead.
- Bound memory across all pages of an ArcGIS call. One Web Mercator expansion
  budget covers the whole call, both fire-weather layers included, and the pages
  together may not exceed `ClientConfig::max_response_bytes` (`InvalidRequest`).
  Before, a paging server could make one call hold gigabytes.

### Changed

- libcurl 7.86 is the minimum. 7.85's `curl/header.h` lacks `extern "C"`, so the
  library never linked against it.

- Report a malformed URL or a scheme other than HTTP(S) as `InvalidRequest`, and a
  redirect loop as `ServerError`. `with_retry` no longer repeats them.
- Map only HTTP 500-599 to `ServerError`; a status above 599 is `Unknown`.
- Retry ArcGIS 429 and 5xx errors sent in HTTP 200 bodies like the same HTTP
  status, one page at a time.
- An ArcGIS error without a usable code reports `http_status` 0 and
  `arcgisCode=0` instead of a made-up 400.

### Fixed

- Apply `ClientConfig::max_response_bytes` to the final response's decoded body. A
  redirect hop's `Content-Length`, or a compressed length over the limit, no longer
  fails a request whose body fits.
- Cap a `Retry-After` too large for int64 at the longest wait instead of ignoring it.
- Reset the daily quota when the clock steps back across midnight.
- Initialize `HttpResponse::status_code` to 0.
- A `std::exception` inside any client call, `std::bad_alloc` included, returns
  `ParseError` instead of escaping from ArcGIS calls.
- Error bodies over 64 KiB are not parsed for their message; the message is the
  start of the body.
- Skip features whose fields are not an object, conditional-intensity polygons
  without a label, and day 1-2 fire-weather polygons with no known `dn` band.
- Read the numeric strings `"nan"` and `"inf"` as 0 instead of passing them on.
- Fall back to `wkid` when `latestWkid` is null or not a number, and ignore a null
  geometry `spatialReference`.
- Link Glaze through its target, so a build that finds an installed Glaze
  (`FETCHCONTENT_TRY_FIND_PACKAGE_MODE`) configures and installs, and MSVC gets the
  options Glaze requires.
- The benchmarks' allocation-counter self-check no longer fails on MSVC.

## [0.4.7] - 2026-11-04

### Fixed

- Preserve Web Mercator polygon boundaries within one metre when converting to longitude/latitude.
- Reject invalid projected coordinates in discarded holes and bound projection expansion per payload.
- Reject malformed Esri points instead of silently changing polygon boundaries.

## [0.4.6] - 2026-11-03

### Fixed

- Convert Esri Web Mercator coordinates to longitude/latitude; reject unsupported projections.
- Reject invalid HTTP timeouts before sending instead of silently disabling the deadline.
- Support shared-library consumers with PIC and exported thread dependencies.
- Check explicit types even under build-named parent folders and preserve allowlist entries.
- Skip non-object properties instead of returning empty watches, storm reports, or discussions.
- Recognize mixed-case HTTP and HTTPS schemes when a base URL is configured.
- Publish prerelease tags as GitHub prereleases.

## [0.4.5] - 2026-10-25

### Fixed

- Reject trailing data after JSON values.
- Keep rate-limit and server-error retry policies independent, reject partial
  `Retry-After` values, and bound invalid or extreme retry delays.
- Avoid overflow in rate-limit intervals and wait deadlines.
- Check formatting before commits without changing staged files.
- Refresh the CMake project version when its header changes.

### Added

- Windows CI and portable loopback HTTP tests using Winsock.

## [0.4.4] - 2026-09-26

### Changed

- Glaze is now 9.0.0. Parsing gives the same results and allocates the same
  memory, and it runs up to 7% fewer instructions.

### Fixed

- A body made of nothing but a number with an empty exponent, such as `1e`,
  parsed as valid JSON and gave an empty result. The clients now return
  `ParseError` and the `parse_*` functions throw, as for any malformed body.

## [0.4.3] - 2026-09-25

### Fixed

- An ArcGIS error object with code 503 was `ServerError`. It is now
  `RateLimited`, the same as an HTTP 503 and as the README and `error.hpp`
  say.

## [0.4.2] - 2026-09-25

### Changed

- `parse_storm_reports` sizes its list of reports once instead of growing it
  one report at a time. On a 624-report day the result holds about 30% less
  memory, since the list no longer keeps the spare room that growth leaves,
  and parsing allocates about 12% fewer bytes.
- The typed `ArcGISClient` queries parse each page once instead of twice,
  so they do about half the CPU work and make about half the allocations.
  Every client also frees a response's text before building the result, so
  a large response such as a day of storm reports peaks lower in memory.

### Fixed

- Builds without floating-point `std::from_chars` (libc++ before 20, and
  macOS targets before 26) parsed numeric strings such as probability labels
  with a string stream, which disagreed with every other build. It read
  `0x10` as 16 and rejected `12abc`, subnormals such as `1e-310`, a bare
  trailing exponent such as `5e`, and, with Apple's libc++, `inf` and `nan`,
  so those fields became 0 on those builds. Every platform now uses the
  fast_float code that Glaze already bundles, which also parses a number in
  about a tenth of the stream's instructions.
- The `parse_*` functions could read past the end of the `std::string_view`
  they were given. A view over the start of a larger buffer could parse as
  if it were the whole buffer, and a view that ran to the end of its buffer
  was read one byte past it. Clients are unaffected, since they parse the
  strings they own.
- The `ErrorCode` comments in `error.hpp` now agree with the README: a bad
  ArcGIS layer id is `InvalidRequest`, HTTP 503 is `RateLimited`, and
  `ParseError` means the body was not JSON.

## [0.4.1] - 2026-09-25

### Added

- `make bench` runs a Google Benchmark suite over every parser and the
  ArcGIS and static-feed clients. Each benchmark also reports the
  allocations and peak and retained heap of one call, and on macOS the
  instructions per call. The `SPC_BUILD_BENCHMARKS` option that builds it is
  off by default and installs nothing.

### Changed

- CI's macOS job builds the way the README does, with Apple Clang and the
  system libcurl, as a universal arm64 and x86_64 binary for macOS 13.4. It
  tests both slices and the consumer checks, then runs the same binary on
  macOS 15 and on an Intel Mac.
- The README leads with a copy-paste quick start and a table of which call
  fetches each product.

### Fixed

- On macOS, any `CMAKE_OSX_DEPLOYMENT_TARGET` below 26.0 failed to compile.
  Floating-point `std::from_chars` was used whenever libc++ was version 20 or
  newer, but Apple's libc++ provides it only from macOS 26. Older targets now
  use the stream parser, so the earliest supported macOS is 13.4.
- The README's error table was wrong about `NotFound`, `ServerError`, and
  `ParseError`, omitted `Unknown`, and overstated Clang 18 support.

## [0.4.0] - 2026-09-25

### Added

- `Watch::year`. Watch numbers restart every year, so `number` alone is not
  unique. `StormReport::wfo` names the issuing NWS office.
- `spc/version.hpp` with `SPC_VERSION_MAJOR`, `SPC_VERSION_MINOR`,
  `SPC_VERSION_PATCH`, `SPC_VERSION_STRING`, and `spc::version()`. It is
  the single source of the version; CMake reads it.
- `point_in_feature` accepts any feature with `rings`: fire weather, Day 4-8,
  conditional intensity, watches, and mesoscale discussions.
- `QueryParams::order_by_fields`. The typed `ArcGISClient` queries order by
  `objectid` so pages stay stable while paging.
- The `SPC_INSTALL` CMake option.
- Examples for fire weather and watches.

### Changed

- **Breaking:** Glaze is now private. No installed header includes it, the
  install no longer ships its headers, and `spc/models/common.hpp`,
  `spc::Json`, and `spc::detail` are gone from the public API.
- **Breaking:** `find_package(spc X.Y)` accepts only the same minor version
  while the major version is 0, because minor releases may break the API.
- **Breaking:** building needs CMake 3.31, which Glaze 8.3 already required,
  and libcurl 7.85. Both are checked at configure time.
- `HttpClient` is safe to share between threads. Concurrent calls use a pool
  of libcurl handles, which keeps connections open between requests. Client
  methods are `const`, and client string parameters take `std::string_view`.
- `HttpResponse::headers` holds only the final response's headers, not those
  of redirect hops.
- `ArcGISClient` parses each page as it arrives and moves its features into
  the result, so peak memory is one page plus the result.
- `RateLimiter::acquire()` sleeps until the next token is due instead of
  polling every 10 ms, and a bounded wait returns false at once when no token
  can arrive in time.
- `ArcGISClient::query_layer` rejects a `QueryParams::f` other than `json`,
  `pjson`, or `geojson` before sending anything.
- **Breaking:** tests, examples, and install rules are on by default only in
  a top-level build, so FetchContent consumers no longer download
  GoogleTest. A consumer that installs its own target linking `spc::spc`
  must now set `SPC_INSTALL=ON`.
- A response over `ClientConfig::max_response_bytes` is `InvalidRequest`
  instead of `NetworkError`, so it is no longer downloaded again on every
  retry.
- `SPC_ENABLE_LTO` is off by default. LTO put compiler-specific bitcode in the
  installed static libraries, which another compiler or compiler version
  could not link.
- CI runs the tests with Clang 18 and libc++, the only toolchain that uses the
  locale-independent number parser's fallback. The release workflow now runs
  the tests and consumer checks before publishing.

### Removed

- **Breaking:** `ArcGISClient::query_active_watches()` and
  `ArcGISClient::query_storm_reports()`, deprecated since 0.2.0 and 0.3.0.
  They always failed. Use `ArchiveClient::watches()` and
  `ArchiveClient::storm_reports()`.
- **Breaking:** `ArcGISClient::query_layer(layer_id, params)`. Pass
  `ArcGISService::Outlooks` to the three-argument overload.
- `spc/geo.hpp` and `RetryResult`, which nothing used.
- The `SPC_NATIVE_ARCH` and `SPC_TUNE_X86_64_V3` options and the forced
  Release flags. Set `CMAKE_CXX_FLAGS` to tune a build.

### Fixed

- `ArchiveClient::storm_reports(start, end, wfo)` returned reports from every
  office. IEM ignores `wfo=` on `lsr.geojson` and filters on `wfos=`.
- `ArcGISClient::query_active_md()` reported NOAA's `NoArea` placeholder as a
  discussion when none was active.
- If the runtime libcurl rejected `CURLOPT_PROTOCOLS_STR`, `HttpClient` sent the
  request anyway and could read `file://` URLs. It now fails the request.
- An allocation failure in the libcurl write callback threw through C code.
- A `Retry-After` header on a redirect hop could set the retry delay.
- libcurl's global cleanup could run before a client created during static
  initialization freed its handle.
- Percent-encoding used `std::isalnum`, which accepts bytes above 0x7F in
  macOS UTF-8 locales, so those bytes reached the URL unencoded.
- A watch number or ArcGIS error code of `inf`, `nan`, or out of `int32`
  range was cast to an integer, which is undefined behavior.
- `RateLimiter` dropped the partial interval on every refill, so tokens
  arrived more slowly than configured. A `max_tokens` of 0 made `acquire()`
  wait forever; it is now treated as 1.
- A default-constructed `Error` left `code` uninitialized.
- ArcGIS error `details`, sent as an array, were dropped from `Error::detail`.
- `RateLimiter::available_tokens()` ignored tokens earned since the last
  acquire, and `daily_requests_remaining()` ignored a new UTC day.
- A `Retry-After` value too large for milliseconds overflowed.
- `HttpClient::config()` on a moved-from client dereferenced null.

## [0.3.0] - 2026-09-04

### Added

- `ArcGISClient::query_fire_weather()` documents its all-or-nothing contract:
  it merges two layers, and a failure on either discards both.
- `Error::from_arcgis`, for ArcGIS logical failure envelopes. It keeps the
  ArcGIS code in `Error::http_status` only while that code is HTTP-shaped
  (100..599) and records it in `Error::detail`, so a code such as 1000 can no
  longer masquerade as an HTTP status.

### Changed

- **HTTP 404 now says which kind of 404 it was.** `ErrorCode::FeedUnavailable`
  ("no active outlook — clear the rows") is produced only by
  `StaticFeedClient`, the one feed where SPC uses 404 that way. A 404 from the
  ArcGIS MapServer or from IEM — a retired product, a renamed service path, a
  wrong base URL — is now `ErrorCode::NotFound`, which was previously
  unreachable. A logical ArcGIS `{"error":{"code":404}}` envelope, which is how
  a renamed MapServer path is actually reported (over HTTP 200), maps to
  `NotFound` as well. Consumers that branch on `is_feed_unavailable()` for
  `ArcGISClient` or `ArchiveClient` results should treat `NotFound` as a fault
  and alert on it instead of clearing rows.
- `Error::from_response` takes a trailing `Feed404` argument stating what a 404
  means for the feed that answered. It defaults to `Feed404::NotFound`, so
  existing calls keep compiling and get the safe reading.
- Release builds no longer default to `-march=x86-64-v3`. The compiler check
  proved only that the compiler accepted the flag, not that the machine
  running the code has AVX2. Set `SPC_TUNE_X86_64_V3=ON` to opt in.
- The Esri-vs-GeoJSON parity test covers every captured fixture pair, not
  just day 1 categorical.
- CI generates `de_DE.UTF-8` so the locale tests run instead of skipping,
  runs with a read-only token, and pins actions to commit SHAs.
- The docs list every CI gate and `make` target.

### Deprecated

- `ArcGISClient::query_storm_reports()`. The SPC MapServer has no Local Storm
  Report layer, so the method always failed without touching the network — it
  now carries the attribute and doc comment its sibling
  `query_active_watches()` already had. Use `ArchiveClient::storm_reports()`.

### Removed

- The two-argument `parse_fire_weather(body, day)` overload. It silently
  assumed `FireWeatherLayer::Outlook`, so a dry-thunderstorm body decoded
  `dn=5` as `"ELEV"` (severity 1) instead of `"IDRT"` (severity 0) — the label
  confusion 0.2.0 fixed, still reachable through the public API. The captured
  day-1 and day-2 payloads carry no LABEL at all, only the shared numeric
  `dn`, so nothing in a body says which layer produced it. Pass the layer
  explicitly: `parse_fire_weather(body, day, FireWeatherLayer::Outlook)`
  restores the old behaviour where that was in fact the right layer.

### Fixed

- **ArcGIS paging advanced `resultOffset` by the requested page size, not by
  the records the server returned.** ArcGIS clamps `resultRecordCount` to the
  layer's own `maxRecordCount`, so a truncated page can be shorter than the
  2000 requested; the offset then skipped the gap and the caller got a
  successful result with a silent hole. `ArcGISPager::advance()` now takes the
  returned record count.
- **`HttpClient` reached the local filesystem.** `is_absolute_url()` only
  recognises `http://` and `https://`, so `file:///etc/hosts` was classified as
  relative, appended to the empty default `base_url`, and handed to libcurl,
  which read the file and returned it as the response body. The transport now
  restricts libcurl to `http` and `https` on the request and on redirects, and
  caps redirects at 10.
- `ClientConfig::max_response_bytes` (64 MB default) bounds a single response
  body. An IEM archive window is caller-chosen and unbounded, and the body was
  buffered whole, then parsed into a full JSON AST, then into the payload.
- Retry honours a `Retry-After` header on 429/503 (delta-seconds form, clamped
  to `max_delay`) instead of retrying a server that asked for 60 s after
  200 ms. The header was already captured and then discarded.
- Retry jitter is applied before the `max_delay` clamp, not after, so a delay
  can no longer exceed the documented ceiling by `jitter_factor`. A
  `max_attempts` of 0 now performs the request once instead of returning a
  fabricated "Max retry attempts exceeded" for a request never made.
- The default `User-Agent` is generated from `PROJECT_VERSION` instead of a
  hard-coded literal, and a test fails if the two ever disagree.
- **Numeric-as-string probabilities were locale-dependent.** `std::stod`
  delegates to `strtod`, which honours the process `LC_NUMERIC`. On a
  comma-decimal host — any application that calls `setlocale(LC_ALL, "")` on a
  de_DE / fr_FR / pt_BR desktop, as Qt and GTK apps do — `strtod("0.15")`
  consumed only `"0"` and returned 0 without throwing. The live Day 4-8 static
  feed carries its probability only as the string `"LABEL": "0.15"`, so the
  feature was dropped by the `probability > 0.0` gate and
  `StaticFeedClient::day4_8()` returned a successful, silently empty payload.
  The same parse gated fire weather's no-risk sentinel filter, so a
  `"Probability Too Low"` polygon shipped as a real band. Both now go through
  a locale-independent `spc::detail::parse_double`, which uses
  `std::from_chars` where the standard library provides it for `double` and a
  classic-locale stream elsewhere (libc++ only implements floating-point
  `from_chars` from version 20; the project's clang-tidy job builds against
  libc++ 18). Output is unchanged in the C locale for every value in the
  fixture corpus; the parse is narrower than `std::stod` only in rejecting
  leading whitespace and a leading `+`, neither of which any SPC payload uses.
- **`RateLimiter` crashed on a zero `refill_interval` (SIGFPE).**
  `RateLimiter::Config` is a public aggregate with no validation, so
  `RateLimiter{{.refill_interval = 0ms}}` reached an integer division by zero
  in `refill()` on the first `try_acquire()`. The constructor now clamps a
  non-positive interval to the 1000 ms default, and clamps `initial_tokens` to
  `max_tokens`.
- **`RateLimiter::acquire()` hung forever once a `daily_limit` was spent.**
  With no `Config::max_wait` it polls `try_acquire()` every 10 ms, and
  `try_acquire()` returns false permanently until the next UTC-midnight reset,
  so the caller's thread spun until then. It now returns false immediately
  when the daily quota is exhausted, since waiting cannot help.
- `ArchiveClient` interpolated `ts`, `sts`, `ets` and `wfo` into IEM query URLs
  with no percent-encoding, while the ArcGIS path in the same file encoded
  every value. `api.hpp` documents the timestamps as ISO 8601, which permits a
  `+HH:MM` offset, and a raw `+` decodes server-side as a space — so an
  offset-bearing timestamp silently queried a different window, and an `&` in
  any of the four injected extra query parameters. All four are now encoded.
- `ArchiveClient` now bounds its rate-limit wait (5 s) instead of blocking the
  caller's thread indefinitely, which also makes the documented
  `ErrorCode::RateLimited` result reachable, and acquires a token per retry
  attempt rather than per call — `with_retry` re-issues up to 4 requests, and
  retries precisely on 429/503, so one token was buying up to four requests
  exactly when IEM was asking for less traffic.
- ArcGIS paging is bounded. A page that reports truncation while carrying no
  records, and a server that never stops reporting truncation, now fail with
  `ErrorCode::ServerError` after at most `ArcGISPager::max_pages()` (100)
  requests instead of looping forever and growing memory without bound.
  `ArcGISPager::offset()` is a `std::int64_t`, so the arithmetic cannot
  overflow.

## [0.2.0] - 2026-09-03

### Added

- ArcGIS access for conditional intensity and day 4 through 8 probability.
- An injectable `HttpTransport` for deterministic client tests and custom
  networking.
- Installed-package and FetchContent consumer checks, ASan, UBSan, TSan, and
  clang-tidy CI.
- A checked NOAA ArcGIS 11.3 layer contract and opt-in live metadata check.

### Changed

- Fire-weather queries now merge both feature layers for every day from 1
  through 8. Each feature records its source layer. Days 1 and 2 expose the
  categorical severity; days 3 through 8 expose a normalized probability.
  Group layers are never used as feature endpoints.
- Static probabilistic feeds now use NOAA's published `day{N}otlk_*` filenames.
- Glaze is now 8.3.0 and GoogleTest is now 1.18.0.
- libcurl global state now initializes once per process instead of once per
  client.

### Deprecated

- `ArcGISClient::query_active_watches()`. NOAA's WWA polygons do not contain
  the SPC fields in `WatchPayload`; use `ArchiveClient::watches()`.

### Fixed

- Corrected the Day 2 tornado and hail probability layers, Day 3 probability,
  and every Day 3 through 8 fire-weather layer.
- Decode NOAA's numeric Day 1 and 2 fire-weather `dn` categories without
  confusing outlook and dry-thunderstorm labels.
- Percent-encoded ArcGIS query values and parse ArcGIS error and paging fields
  as JSON.
- Invalid product combinations now fail before network access.

## [0.1.1] - 2026-06-06

### Fixed

- **`parse_probabilistic` probability scale (100x bug).** The day-1/2/3
  probabilistic-outlook parser divided every isopleth value by 100
  unconditionally, assuming `LABEL`/`dn` is an integer percent (`"2"`,
  `"5"`). The live `www.spc.noaa.gov` and ArcGIS GeoJSON feeds actually
  ship the value as an already-normalized fraction (`"0.02"`, `"0.30"`),
  so a 2% tornado risk parsed to `0.0002` instead of `0.02`. Now
  is normalized like the day4-8 path (`pct > 1.0 ? pct / 100.0 : pct`):
  integer percents are divided, fractions pass through. Both forms are
  pinned by regression tests (`Parser.ProbabilisticFractionalLabel`,
  `Corpus.ProbabilisticParsesAndScales`). Callers always receive `[0, 1]`
  values after upgrading.

## [0.1.0] - 2026-05-17

Initial public release. Open-source C++23 SDK for NOAA Storm Prediction Center
(SPC) severe-weather products, with a resilient GeoJSON/Esri parser covering
case-variant keys, numeric-as-string labels, and Polygon/MultiPolygon geometry.

### Added

- **`spc_core`**: `Error`/`Result<T>` (`std::expected`-based; adds
  `ErrorCode::FeedUnavailable` for SPC's HTTP-404 "no active outlook"),
  token-bucket `RateLimiter`, exponential-backoff `retry`, GeoJSON
  pagination helpers incl. `ArcGISPager` (2000-record offset paging,
  stops on `exceededTransferLimit == false`), `geometry.*` (ray-cast
  point-in-polygon), and `types.hpp` (outlook shapes).
- **`spc_http`**: pimpl GET-only `HttpClient` built on libcurl
  (`FOLLOWLOCATION` / `NOSIGNAL` / `ACCEPT_ENCODING` / `UA`) with
  absolute-URL pass-through so one client serves `spc.noaa.gov`, the ArcGIS
  MapServer, and the IEM archive.
- **`spc_models`**: null-safe `glz::generic` helpers,
  `severity_from_label` / `parse_categorical` / `parse_probabilistic`
  AST walkers, and GeoJSON + Esri-FeatureSet parsers.
- Layered CMake static libs `spc_core → spc_http → spc_models →
  spc_api → spc` with `install(EXPORT)` + `spc::` namespace and a
  `find_package(spc)` config.
- Build and lint tooling: `Makefile` (build/test/lint/format/coverage),
  `.clang-format`, `.editorconfig`, `.markdownlint-cli2.yaml`,
  `tools/cpp_auto_audit.py` (empty allowlist), GitHub Actions CI
  (linux + macos + markdown-lint) and tag-driven release workflow.

### JSON library choice

`spc-cpp` parses JSON with **[Glaze](https://github.com/stephenberry/glaze)
v7.6.0**. SPC's `properties` block is shape-loose (case-variant `LABEL` vs
`label` vs `dn`; a probabilistic `LABEL` that is sometimes the string
`"5"` and sometimes the number `5`) and its geometry is polymorphic
(`Polygon` vs `MultiPolygon`). The parser walks a `glz::generic` AST rather
than a static `glz::meta` schema so it handles every published feed shape
consistently.
