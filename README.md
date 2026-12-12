# spc-cpp

[![CI](https://github.com/Reddimus/spc-cpp/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/Reddimus/spc-cpp/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/Reddimus/spc-cpp)](https://github.com/Reddimus/spc-cpp/releases)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-blue.svg)](https://en.cppreference.com/cpp/23)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

A C++23 library for reading NOAA Storm Prediction Center (SPC) outlooks, watches, mesoscale discussions and local storm reports. No API key required. For current forecasts, visit the [Storm Prediction Center](https://www.spc.noaa.gov/). The maps here are saved examples, not live warnings.

![Day 2 outlook for May 18, 2026, with Wichita marked inside the yellow and orange outlines](docs/assets/outlook-overview.png)

**Why only enhanced risk?** Wichita falls inside the orange enhanced (`ENH`) area, in a hole in the yellow slight (`SLGT`) area. `CategoricalMap` excludes the hole. The older `point_in_feature` checks outer rings only and reports both. Points exactly on an edge can go either way.

[Install](#install-and-build) · [API reference (main)](https://reddimus.github.io/spc-cpp/) · [v0.4.20 reference](https://reddimus.github.io/spc-cpp/v0.4.20/) · [Report a bug or request a feature](https://github.com/Reddimus/spc-cpp/issues/new/choose)

## Try the map without writing C++

**Homebrew (macOS 13.4+, Intel or Apple silicon):** Install the prebuilt command and SDK from this repository and try the saved Wichita map:

```bash
brew tap reddimus/spc-cpp https://github.com/Reddimus/spc-cpp
brew install reddimus/spc-cpp/spc-cpp
spc-outlook -97.34 37.69 --file "$(brew --prefix spc-cpp)/share/spc-cpp/sample.geojson"
```

**Direct download:** Choose the [v0.4.20 archive](https://github.com/Reddimus/spc-cpp/releases/tag/v0.4.20) ending in `macos-universal.tar.gz` or `Linux-x86_64.tar.gz` (Ubuntu 24.04 x86-64, `libcurl4t64` and `ca-certificates`). Compare `shasum -a 256 FILENAME` (Linux: `sha256sum FILENAME`) with `SHA256SUMS`. Extract and run inside the folder:

```bash
bin/spc-outlook -97.34 37.69 --file sample.geojson
```

```text
Saved GeoJSON: expired (2026-05-18 12:00Z to 2026-05-19 12:00Z)
Matches: ENH
```

Omit `--file` and its path for Day 1 or replace both with `--day 2` or `--day 3`. Coordinates are **longitude, latitude** and stay on your machine. The command rejects expired downloads, not saved files. The UTC period doesn't guarantee the latest issuance. `Matches: none` is not an all-clear.

## Quick start

Save this as `main.cpp` to check Wichita against the live Day 1 map:

```cpp
#include "spc/spc.hpp"

#include <iostream>
#include <string_view>
#include <vector>

int main() {
    const spc::Result<spc::CategoricalMap> map = spc::ArcGISClient{}.query_categorical_map(1);
    if (!map) {
        std::cerr << map.error().message << "\n";
        return 1;
    }
    const spc::Result<std::vector<std::string_view>> labels = map->labels_at({-97.34, 37.69});
    if (!labels) {
        std::cerr << labels.error().message << "\n";
        return 1;
    }
    std::cout << "Highest match: " << (labels->empty() ? "none" : labels->back()) << "\n";
}
```

Reuse the map for other locations. `Highest match: none` means the lookup succeeded but no band matched. `map->empty()` tells you whether the whole outlook was empty. Unlike the command, this example leaves the validity check to you.

## Supported products

<details>
<summary>Show four example maps (9-second looping animation)</summary>

![Day 1 storm categories, wind probabilities, fire risk, then archived watches and storm reports](docs/assets/products-demo.gif)

</details>

```mermaid
flowchart LR
    App["Your C++23 App"] --> AG["ArcGISClient (Primary)"]
    App --> SF["StaticFeedClient (Fallback)"]
    App --> AR["ArchiveClient (Rate-limited)"]
    AG --> NOAA["NOAA ArcGIS MapServers"]
    SF --> SPC["SPC Static GeoJSON"]
    AR --> IEM["IEM Archive API"]
    NOAA --> Out["Typed payloads or CategoricalMap"]
    SPC --> Out
    IEM --> Archive["Watches and reports"]
```

| Product | Call |
| --- | --- |
| Categorical outlook, days 1-3 | `ArcGISClient::query_categorical(day)` |
| Categorical point lookups, days 1-3 | `ArcGISClient::query_categorical_map(day)` |
| Probabilistic outlook, days 1-3 | `ArcGISClient::query_probabilistic(day, hazard)` |
| Conditional intensity, days 1-3 | `ArcGISClient::query_conditional_intensity(day, hazard)` |
| Severe outlook, days 4-8 | `ArcGISClient::query_day4_8(day)` |
| Fire weather, days 1-8 | `ArcGISClient::query_fire_weather(day)` |
| Active mesoscale discussions | `ArcGISClient::query_active_md()` |
| Any ArcGIS layer as raw JSON | `ArcGISClient::query_layer(service, layer_id, params)` |
| Watches, current or historical | `ArchiveClient::watches(timestamp)` |
| Storm reports between two times | `ArchiveClient::storm_reports(start, end, office)` |

- For [NOAA ArcGIS](https://mapservices.weather.noaa.gov/vector/rest/services/), `hazard` is `"tornado"`, `"hail"`, or `"wind"` on days 1-2, and `"severe"` on day 3.
- `StaticFeedClient::day_categorical`, `day_probabilistic`, and `day4_8` fetch outlooks from [SPC's GeoJSON files](https://www.spc.noaa.gov/gis/) as a fallback. Day 4-8 files can lag a day behind ArcGIS, so check `issued_at` there.
- `ArchiveClient` limits requests to the [Iowa Environmental Mesonet (IEM)](https://mesonet.agron.iastate.edu/api/) to a burst of 2, then 1 per second. Share one instance across your app. See [`include/spc/api.hpp`](include/spc/api.hpp) for full signatures.

## Install and build

For C++ use a C++23 compiler (GCC 13+, Clang 18+ with libc++ or 19+ with libstdc++, Apple Clang 17+, or MSVC) and libcurl 7.86+ (`libcurl4-openssl-dev` on Ubuntu, built into macOS, or via `vcpkg.json` on Windows).

### Prebuilt SDK

Save `CMakeLists.txt` next to `main.cpp`. The quick start needs 0.4.20 or a later 0.4.x release. Pre-1.0 minor releases can change the API.

```cmake
cmake_minimum_required(VERSION 3.28)
project(myapp LANGUAGES CXX)
find_package(spc 0.4.20 REQUIRED)
add_executable(myapp main.cpp)
target_link_libraries(myapp PRIVATE spc::spc)
```

Replace `/your/prefix` with the extracted folder or the output of `brew --prefix spc-cpp`:

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH=/your/prefix
cmake --build build --parallel
./build/myapp
```

### From source

Glaze requires CMake 3.31+ (`sudo snap install cmake --classic` on Ubuntu 24.04). To build with your project, replace the `find_package` line with this block and omit `-DCMAKE_PREFIX_PATH`:

```cmake
include(FetchContent)
FetchContent_Declare(spc_cpp
    GIT_REPOSITORY https://github.com/Reddimus/spc-cpp.git
    GIT_TAG v0.4.20
)
FetchContent_MakeAvailable(spc_cpp)
```

Or install from a checkout for use with `find_package` (add `-DSPC_BUILD_CLI=ON` for the command):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSPC_BUILD_TESTS=OFF
cmake --build build --parallel
cmake --install build --prefix /your/prefix
```

### Platform notes

- **Windows:** Configure with `-DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake`, build with `--config Release`, and test with `ctest --test-dir build -C Release`.
- **macOS:** Add `-DCMAKE_OSX_DEPLOYMENT_TARGET=13.4` to target older macOS releases, or `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` with the system libcurl for a universal binary.
- **Installed downstream libraries:** Set `set(SPC_INSTALL ON)` before `FetchContent_MakeAvailable(spc_cpp)` so `install(EXPORT)` includes `spc-cpp` targets.

## Errors and offline parsing

`query_categorical_map`, `StaticFeedClient::day_categorical_map` and `spc::parse_categorical_map(body)` (complete SPC GeoJSON) return `Result<CategoricalMap>`. Check `map->validity_at(time)` for an upcoming, in-effect, expired or unknown UTC period. `labels_at` returns distinct matches in increasing order (`TSTM` before `MRGL`). Invalid coordinates fail rather than returning an empty list.

Client calls return `spc::Result<T>` (`std::expected<T, spc::Error>`) and never throw on network or data errors.

```mermaid
flowchart LR
    Req["Client Call"] --> Net{"Transport / HTTP Result"}
    Net -- "Timeout, 429, 5xx" --> Retry["Automatic Retry with Backoff"]
    Retry -- "Exhausted" --> Err1["NetworkError / RateLimited / ServerError"]
    Net -- "404 on static feed" --> Unavail["FeedUnavailable (no active product)"]
    Net -- "Bad input, bad URL, over limit" --> Inv["InvalidRequest"]
    Net -- "Malformed JSON or geometry" --> Parse["ParseError"]
```

| Code | Meaning |
| --- | --- |
| `NetworkError` | Connection, TLS, or timeout failure, or a reply that is not HTTP, after retries. |
| `RateLimited` | HTTP 429/503 after retries, or `ArchiveClient` wait limit (> 5 s) exceeded. |
| `ServerError` | HTTP 5xx (other than 503), redirect loop, or non-converging ArcGIS paging. |
| `InvalidRequest` | Invalid arguments, non-HTTP(S) URL, blocked HTTPS-to-HTTP redirect, HTTP 400, ArcGIS error, or payload > 64 MiB. |
| `NotFound` | Retired URL or ArcGIS service path. |
| `FeedUnavailable` | `StaticFeedClient` only: SPC has not issued this product yet (normal outside active windows). |
| `ParseError` | Malformed JSON, unconvertible Esri geometry, or allocation failure. |
| `Unknown` | Any other HTTP status (in `Error::http_status`), such as 422 on a bad `ArchiveClient` timestamp. |

ArcGIS errors returned inside HTTP 200 JSON bodies are handled automatically (429 and 5xx are retried per page).

You can also parse payloads directly offline via `spc::parse_categorical`, `spc::parse_probabilistic`, `spc::parse_conditional_intensity`, `spc::parse_day4_8`, `spc::parse_fire_weather`, `spc::parse_mesoscale_discussions`, `spc::parse_watches`, and `spc::parse_storm_reports`. They throw `std::runtime_error` on malformed JSON or invalid Esri geometry.

- **Coordinates:** Returned as `(lon, lat)` degrees. Esri Web Mercator (`3857`, `102100`, `102113`) is converted to degrees within 1 m accuracy; `4326`, `4269`, and unreferenced data are kept as degrees. Other spatial references fail (use `QueryParams::f = "geojson"` with `query_layer`, or request `outSR=4326` when fetching Esri JSON for offline parsing).
- **Resource bounds:** With `HttpClient`, decoded responses are capped at `ClientConfig::max_response_bytes` (64 MiB default; `0` disables the cap), shared across all pages and layers of an `ArcGISClient` call. Custom transports must bound individual responses themselves (`ArcGISClient` applies a 64 MiB paging budget across pages without refusing the first response), and offline `parse_*` functions have no byte cap. Projected edge expansion is capped at 1,000,000 added points per payload (shared across all pages and layers of an `ArcGISClient` call).

## Configuration and threads

Use `spc::ClientConfig` to set a custom user agent, request timeout (15 s default), or max response size (64 MiB default):

```cpp
const spc::ArcGISClient client{
    spc::ClientConfig{.user_agent = "myapp/1.0 (you@example.com)"}
};
```

Default clients are thread-safe, and each instance owns its own pooled libcurl transport; pass a shared `std::shared_ptr<spc::HttpClient>` to reuse one pool across multiple clients. To plug in your own HTTP client or mock responses in tests, implement `spc::HttpTransport` (concurrent `get` calls must be thread-safe):

```mermaid
flowchart LR
    AG["ArcGISClient"] --> T{{"HttpTransport"}}
    SF["StaticFeedClient"] --> T
    AR["ArchiveClient"] --> T
    T --> HC["HttpClient (default: pooled libcurl)"]
    T --> Own["Your Transport or Test Mock"]
```

```cpp
struct MyTransport final : spc::HttpTransport {
    spc::Result<spc::HttpResponse> get(std::string_view url) const override;
};
const spc::ArcGISClient client{std::make_shared<MyTransport>()};
```

## Examples

Run `make run-` followed by an [example](examples/) name: `parse_outlook` (offline), `arcgis`, `static_feed`, `fire_weather`, `archive`, or `watches`. The [annotated examples](https://reddimus.github.io/spc-cpp/examples.html) link each call to its reference.

## Contributing and security

See [CONTRIBUTING.md](CONTRIBUTING.md) to set up a dev environment and run checks, and [SECURITY.md](SECURITY.md) for reporting vulnerabilities.

## License

[MIT](LICENSE)
