# spc-cpp

[![CI](https://github.com/Reddimus/spc-cpp/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/Reddimus/spc-cpp/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/Reddimus/spc-cpp)](https://github.com/Reddimus/spc-cpp/releases)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-blue.svg)](https://en.cppreference.com/cpp/23)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![Sponsor](https://img.shields.io/badge/Sponsor-GitHub%20Sponsors-ea4aaa?logo=githubsponsors&logoColor=white)](https://github.com/sponsors/Reddimus)

Check a location against a NOAA Storm Prediction Center (SPC) outlook from the terminal or C++23. No API key required. These maps are saved examples, not live warnings. For current forecasts, visit the [Storm Prediction Center](https://www.spc.noaa.gov/).

[Explore four maps without installing](#supported-products) · [Build a C++ app](#install-and-build) · API reference: [v0.4.28](https://reddimus.github.io/spc-cpp/v0.4.28/) / [main](https://reddimus.github.io/spc-cpp/) · [Releases](https://github.com/Reddimus/spc-cpp/releases) · [Report a bug or request a feature](https://github.com/Reddimus/spc-cpp/issues/new/choose)

![Day 2 outlook for May 18, 2026, with Wichita marked inside the yellow and orange outlines](docs/assets/outlook-overview.png)

**What did the map show for Wichita?** Enhanced risk (`ENH`). The orange area sits in a hole in the yellow slight-risk (`SLGT`) area, so the city matches only orange. Here's the result from the saved map:

```text
Saved GeoJSON: expired (2026-05-18 12:00Z to 2026-05-19 12:00Z)
Matches: ENH
```

## Try the map without writing C++

**macOS 13.4+ with Homebrew** (Intel or Apple silicon): paste these commands into Terminal to reproduce the result:

```bash
brew tap reddimus/spc-cpp https://github.com/Reddimus/spc-cpp
brew install reddimus/spc-cpp/spc-cpp
spc-outlook -97.34 37.69 --file "$(brew --prefix spc-cpp)/share/spc-cpp/sample.geojson"
```

For the offline Day 4 example, run `spc-static-feed "$(brew --prefix spc-cpp)/share/spc-cpp/day4.geojson"`.

**Stable downloads ([v0.4.28](https://github.com/Reddimus/spc-cpp/releases/tag/v0.4.28)):** Each archive includes both commands, saved maps and the C++ SDK. No compiler or GitHub login needed to run the commands. Earlier releases can return expired Day 4–8 static outlooks.

- **Windows:** [x64](https://github.com/Reddimus/spc-cpp/releases/download/v0.4.28/spc-cpp-0.4.28-Windows-x86_64.zip) or [ARM64](https://github.com/Reddimus/spc-cpp/releases/download/v0.4.28/spc-cpp-0.4.28-Windows-aarch64.zip). No Visual C++ Redistributable needed. In PowerShell: `(Get-FileHash FILENAME).Hash`.
- [macOS 13.4+](https://github.com/Reddimus/spc-cpp/releases/download/v0.4.28/spc-cpp-0.4.28-macos-universal.tar.gz) (Intel or Apple silicon): `shasum -a 256 FILENAME`.
- **Ubuntu 24.04:** [x86-64](https://github.com/Reddimus/spc-cpp/releases/download/v0.4.28/spc-cpp-0.4.28-Linux-x86_64.tar.gz) or [ARM64](https://github.com/Reddimus/spc-cpp/releases/download/v0.4.28/spc-cpp-0.4.28-Linux-aarch64.tar.gz). Install `libcurl4t64` and `ca-certificates`. Check with `sha256sum FILENAME`.

**Verify before extracting.** Compare the hash with [SHA256SUMS](https://github.com/Reddimus/spc-cpp/releases/download/v0.4.28/SHA256SUMS). To check provenance, save [provenance.jsonl](https://github.com/Reddimus/spc-cpp/releases/download/v0.4.28/provenance.jsonl) beside the archive. With Python 3 and GitHub CLI, run [verify_download.py](tools/verify_download.py) from a trusted checkout. Replace `FILENAME` with the unrenamed file. The check binds its name and hash to the release workflow, tag and commit.

```bash
python3 tools/verify_download.py FILENAME 44445917ccbdfeef31bddda7440fbc137e03f9c8 --tag v0.4.28
```

Extract the whole archive. In the folder containing `sample.geojson`, run `./bin/spc-outlook.exe -97.34 37.69 --file sample.geojson` in PowerShell, or on macOS and Linux:

```bash
bin/spc-outlook -97.34 37.69 --file sample.geojson
```

**Prefer step-by-step prompts?** In the same folder, run `bin/spc-outlook --guide` (`./bin/spc-outlook.exe --guide` in PowerShell). Enter `file`, `sample.geojson`, `-97.34` and `37.69` on separate lines. The guide prints `Highest match: Enhanced risk (ENH)`. Leave any answer blank to cancel.

For a live outlook, choose `1`, `2` or `3` in the guide or replace `--file` and its path with `--day 1`, `--day 2` or `--day 3`. NOAA receives a map request, not your **longitude, latitude**. The command rejects expired downloads. `Matches: none` is not an all-clear.

**If a download fails or the outlook has expired**, type `retry` in the guide to try the same day again, or `file` to inspect a saved map at the same location. Choosing `file` at this prompt still exits `1` because a saved map cannot confirm current conditions. The guide shows the issue time and age when available. If a file fails to open or parse, enter a corrected path. Use `--help` for exit codes.

**Try Day 4 offline:** In the same folder, run `bin/spc-static-feed day4.geojson` (`./bin/spc-static-feed.exe day4.geojson` in PowerShell). The saved map shows a 15% contour over Tulsa. Replace the filename with `--compare` to compare two archived Wichita forecasts online.

## Quick start

Check Wichita against the live Day 1 map. [Download the C++ starter](https://reddimus.github.io/spc-cpp/spc-starter.zip) and follow the [build steps](#starter-zip), or save this as `main.cpp`:

```cpp
#include "spc/spc.hpp"

#include <chrono>
#include <iostream>
#include <string_view>
#include <vector>

int main() {
    const spc::Result<spc::CategoricalMap> map = spc::ArcGISClient{}.query_categorical_map(1);
    if (!map) {
        std::cerr << map.error().message << "\n";
        return 1;
    }
    using namespace std::chrono;
    const sys_seconds now = floor<seconds>(system_clock::now());
    if (map->validity_at(now) == spc::OutlookValidity::Expired) {
        std::cerr << "Outlook expired. Check https://www.spc.noaa.gov/\n";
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

Reuse the map for other locations. `Highest match: none` means the lookup succeeded but no band matched. `map->empty()` tells you whether the whole outlook was empty.

## Supported products

[Play the four saved maps (16 seconds, silent)](https://reddimus.github.io/spc-cpp/maps.mp4)

<details>
<summary>Read the maps at your own pace</summary>

**Storm categories.** On May 17, 2026, the highest category shown over the Plains was enhanced. The colors describe risk levels, not storm reports.

![General thunderstorms across much of the US, with marginal, slight and enhanced risk over the Plains](docs/assets/storm.webp)

**Wind.** The same day's wind outlook shows probabilities instead of categories. A value of `0.30` in the response means 30%.

![Wind probability rises from 5% to 15% to 30% toward the center of the Plains outlook](docs/assets/wind.webp)

**Fire weather.** The pink area marks extremely critical conditions, not the location of a fire.

![Elevated fire weather in California and the Southwest, with critical and extremely critical areas in the southern Plains](docs/assets/fire.webp)

**Watches and reports.** On April 26, 2024, the archive shows three tornado watches. Dots are local reports, including some outside those watch areas.

![Three outlined watch areas across the central US with tornado, hail, wind and other reports](docs/assets/reports.webp)

</details>

```mermaid
flowchart LR
    App["Your C++23 App"] --> AG["ArcGISClient (Primary)"]
    App --> SF["StaticFeedClient (Fallback)"]
    App --> AR["ArchiveClient (Rate-limited)"]
    AG --> NOAA["NOAA ArcGIS MapServers"]
    SF --> SPC["SPC Static GeoJSON"]
    AR --> IEM["IEM Archive API"]
    NOAA --> Out["Typed payloads or point maps"]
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
| Severe probability at a point, days 4-8 | `StaticFeedClient::day4_8_map(day)` or `archived_day4_8_map(day, date, cycle)` |
| Fire weather, days 1-8 | `ArcGISClient::query_fire_weather(day)` |
| Active mesoscale discussions | `ArcGISClient::query_active_md()` |
| Any ArcGIS layer as raw JSON | `ArcGISClient::query_layer(service, layer_id, params)` |
| Watches, current or historical | `ArchiveClient::watches(timestamp)` |
| Storm reports between two times | `ArchiveClient::storm_reports(start, end, office)` |

- For [NOAA ArcGIS](https://mapservices.weather.noaa.gov/vector/rest/services/), `hazard` is `"tornado"`, `"hail"`, or `"wind"` on days 1-2, and `"severe"` on day 3.
- `StaticFeedClient` fetches [SPC GeoJSON](https://www.spc.noaa.gov/gis/). **On v0.4.24 and earlier, use `ArcGISClient::query_day4_8`**: the old static URLs can return expired outlooks with HTTP 200. Starting in v0.4.25, `day4_8` and `day4_8_map` check the forecast period and require an issue less than 24 hours old, even when SPC draws no areas. That does not guarantee the latest issuance.
- `ArchiveClient` limits requests to the [Iowa Environmental Mesonet (IEM)](https://mesonet.agron.iastate.edu/api/) to a burst of 2, then 1 per second. Share one instance across your app. See [`include/spc/api.hpp`](include/spc/api.hpp) for full signatures.

## Install and build

[Build and test from source on Windows 11 or Ubuntu under WSL 2](CONTRIBUTING.md#windows-11-and-ubuntu-on-wsl).

Use a C++23 compiler (GCC 13+, Clang 18+ with libc++ or 19+ with libstdc++, Apple Clang 17+, or MSVC 19.44+) and libcurl 7.86+. The Windows starter builds libcurl for you.

### Starter ZIP

Both source ZIPs use CMake 3.28+ without Git or [vcpkg](#vcpkg). After verification, extract your project and enter its folder.

- [Stable starter](https://reddimus.github.io/spc-cpp/spc-starter.zip) (`spc-starter`): build the Day 1 quick start with the pinned release.
- [Source preview](https://reddimus.github.io/spc-cpp/spc-preview.zip) (`spc-preview`): try Day 4–8 maps with the bundled `main` snapshot, not a signed release. Keep `spc-<commit>.tar` beside `spc.cmake`.

**Prebuilt previews:** These commands and SDKs are not releases. The rolling build follows `main`. The pinned build stays on [commit `0d4f198`](https://github.com/Reddimus/spc-cpp/commit/0d4f198ab96bba36cbe6df7452eb11c022bc6b3a).

| Platform | Rolling | Pinned |
| --- | --- | --- |
| Windows | [x64](https://reddimus.github.io/spc-cpp/spc-preview-Windows-x86_64.zip) · [ARM64](https://reddimus.github.io/spc-cpp/spc-preview-Windows-aarch64.zip) | [x64](https://reddimus.github.io/spc-cpp/previews/0d4f198ab96bba36cbe6df7452eb11c022bc6b3a/spc-preview-Windows-x86_64.zip) · [ARM64](https://reddimus.github.io/spc-cpp/previews/0d4f198ab96bba36cbe6df7452eb11c022bc6b3a/spc-preview-Windows-aarch64.zip) |
| macOS 13.4+ | [Intel and Apple silicon](https://reddimus.github.io/spc-cpp/spc-preview-macos-universal.tar.gz) | [Intel and Apple silicon](https://reddimus.github.io/spc-cpp/previews/0d4f198ab96bba36cbe6df7452eb11c022bc6b3a/spc-preview-macos-universal.tar.gz) |
| Ubuntu 24.04 with `libcurl4t64` and `ca-certificates` | [x86-64](https://reddimus.github.io/spc-cpp/spc-preview-Linux-x86_64.tar.gz) · [ARM64](https://reddimus.github.io/spc-cpp/spc-preview-Linux-aarch64.tar.gz) | [x86-64](https://reddimus.github.io/spc-cpp/previews/0d4f198ab96bba36cbe6df7452eb11c022bc6b3a/spc-preview-Linux-x86_64.tar.gz) · [ARM64](https://reddimus.github.io/spc-cpp/previews/0d4f198ab96bba36cbe6df7452eb11c022bc6b3a/spc-preview-Linux-aarch64.tar.gz) |

**Verify before extracting.** Save the matching `spc-provenance.jsonl` beside the file and use the full `COMMIT` below, without `--tag`:

- **Rolling downloads and both starter ZIPs:** [checksums](https://reddimus.github.io/spc-cpp/downloads.sha256) · [bundle](https://reddimus.github.io/spc-cpp/spc-provenance.jsonl) · [deployed commit](https://reddimus.github.io/spc-cpp/preview-commit.txt) (check against [CI](https://github.com/Reddimus/spc-cpp/actions/workflows/ci.yml?query=branch%3Amain+event%3Apush+is%3Asuccess)).
- **Pinned downloads:** [checksums](docs/previews/0d4f198ab96bba36cbe6df7452eb11c022bc6b3a.sha256) · [bundle](https://reddimus.github.io/spc-cpp/previews/0d4f198ab96bba36cbe6df7452eb11c022bc6b3a/spc-provenance.jsonl) · `0d4f198ab96bba36cbe6df7452eb11c022bc6b3a`.

```bash
python3 tools/verify_download.py FILENAME COMMIT
```

Extract the prebuilt preview and enter its folder. Use `bin/spc-static-feed` (`./bin/spc-static-feed.exe` in PowerShell) or the source preview's `myapp`. Without arguments, both check Wichita on Days 1–8. The live maps can come from different issues.

| Argument | What you'll see |
| --- | --- |
| `day4.geojson` (offline) | `15% contour over Tulsa` in the saved May 16, 2026 outlook. |
| `--compare` (online) | Wichita moved from the 15% contour on Day 5 to 30% on Day 4. Both archived forecasts cover May 18–19, 2026, noon to noon UTC. |
| `--version` | The preview's `spc::version()` and `SPC_VERSION_STRING` end in `-preview.g` followed by the full commit ID. |

**macOS and Linux:** Use system libcurl (built into macOS; install `libcurl4-openssl-dev` on Ubuntu).

```bash
cmake --preset system
cmake --build build-system --parallel
./build-system/myapp
```

**Windows:** Install Visual Studio's **Desktop development with C++** workload and a matching CMake (4.2+ for Visual Studio 2026). The preset builds static libcurl with Windows TLS (Schannel). To select a target, add `-A x64` or `-A ARM64` to the first command.

```powershell
cmake --preset windows
cmake --build build-windows --config Release --parallel
.\build-windows\Release\myapp.exe
```

### CMake project

Save `CMakeLists.txt` next to `main.cpp`. The quick start needs 0.4.20 or a later 0.4.x release. For `Day48Map`, request 0.4.25 instead. Pre-1.0 minor releases can change the API.

```cmake
cmake_minimum_required(VERSION 3.28)
project(myapp LANGUAGES CXX)
find_package(spc 0.4.20 REQUIRED)
add_executable(myapp main.cpp)
target_link_libraries(myapp PRIVATE spc::spc)
```

### Prebuilt SDK

Replace `/your/prefix` with the extracted folder or the output of `brew --prefix spc-cpp`. On Windows, see the [platform notes](#platform-notes) first.

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH=/your/prefix
cmake --build build --parallel
./build/myapp
```

### vcpkg

The [stable starter](#starter-zip) pins both the project's Git registry and the built-in dependencies. Set `VCPKG_ROOT` to your [vcpkg installation](https://learn.microsoft.com/vcpkg/get_started/get-started), then run:

```bash
cmake --preset vcpkg
cmake --build build --config Release
```

Run `./build/myapp` or `./build/Release/myapp.exe` with Visual Studio. If the build path contains spaces, OpenSSL can fail. Add `-B /path/without/spaces` to the first command and use that directory instead of `build` afterward.

**Existing project?** Save [vcpkg.json](https://reddimus.github.io/spc-cpp/vcpkg.json) beside `CMakeLists.txt` or merge its `spc-cpp` dependency and registry into your manifest. Configure with the vcpkg toolchain and use the same `find_package` call as above. Keep the pins in version control until you choose to update.

### From source

With CMake 3.28+, save [spc.cmake](https://reddimus.github.io/spc-cpp/spc.cmake) beside `CMakeLists.txt` and replace `find_package` with `include(spc.cmake)`. On Windows, add `-DSPC_FETCH_CURL=ON` to build libcurl too. The file pins the SDK and curl archives by SHA-512.

For the pinned Day 4–8 preview without Git or Pages, use [spc-preview.cmake](cmake/spc-preview.cmake) and `include(spc-preview.cmake)` instead. It checks the GitHub source archive by SHA-256 and needs an installed libcurl development package.

With Git, fetch the signed `v0.4.28` tag (see [Releases](https://github.com/Reddimus/spc-cpp/releases)):

```cmake
include(FetchContent)
FetchContent_Declare(spc_cpp
    GIT_REPOSITORY https://github.com/Reddimus/spc-cpp.git
    GIT_TAG v0.4.28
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

- **Windows:** For the prebuilt SDK, use Visual Studio 2026 (CMake 4.2+), copy the ZIP's `vcpkg.json` next to `CMakeLists.txt` (or add `curl` to your manifest), and set `-DCMAKE_PREFIX_PATH` to the extracted SDK. Configure with `-DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake` and `-A x64` or `-A ARM64` to match the ZIP. Build with `--config Release` and run `./build/Release/myapp.exe`.
- **macOS:** Add `-DCMAKE_OSX_DEPLOYMENT_TARGET=13.4` to target older macOS releases, or `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` with the system libcurl for a universal binary.
- **Installed downstream libraries:** Set `set(SPC_INSTALL ON)` before `FetchContent_MakeAvailable(spc_cpp)` so `install(EXPORT)` includes `spc-cpp` targets.

## Errors and offline parsing

Both point maps exclude holes and reject invalid coordinates. Exact polygon edges can go either way.

- **Days 1–3:** `query_categorical_map`, `StaticFeedClient::day_categorical_map` and `spc::parse_categorical_map(body)` return `Result<CategoricalMap>`. `validity_at(time)` checks the UTC period, not whether a newer map exists.
- **Days 4–8:** [Fetch a map](examples/static_feed.cpp) or use `spc::parse_day4_8_map(body, day)` for saved SPC GeoJSON. `probability_at({lon, lat})` returns the highest matching contour (`0.15` means 15%). A successful `nullopt` means no contour covers that point, not zero risk. On empty maps, `quiet_reason()` distinguishes low potential from low predictability when SPC supplies the label.
- **Compare updates:** Request the UTC issue date and `Day48Cycle` (`Daily`, `Initial0900`, `Initial1000` or `Update2130`). The cycle selects one archive URL, with no live fallback. The issue time distinguishes morning from afternoon, not the two morning schedules. `first.compare_at(point, update)` requires a later issue covering the same 12Z-to-12Z period.

If a refresh fails, report the error. If you show a previous map, mark it as saved and show `issued_at()` and `valid_until()` when available. Never turn an error into `none`.

| Day 1–3 lookup | Saved Wichita result | Risk order |
| --- | --- | --- |
| `CategoricalMap::labels_at` excludes holes | `ENH` | Distinct matches, lowest first (`TSTM` before `MRGL`) |
| `point_in_feature` checks outer rings only | `SLGT` and `ENH` | `TSTM` and `MRGL` both have severity 1 |

Client calls return `spc::Result<T>` (`std::expected<T, spc::Error>`) and never throw on network or data errors.

```mermaid
flowchart LR
    Req["Client Call"] --> Net{"Transport / HTTP Result"}
    Net -- "Timeout, 429, 5xx" --> Retry["Automatic Retry with Backoff"]
    Retry -- "Exhausted" --> Err1["NetworkError / RateLimited / ServerError"]
    Net -- "404 on live static feed" --> Unavail["FeedUnavailable (no active product)"]
    Net -- "Bad input, bad URL, over limit" --> Inv["InvalidRequest"]
    Net -- "Malformed JSON or geometry" --> Parse["ParseError"]
```

| Code | Meaning |
| --- | --- |
| `NetworkError` | Connection, TLS, or timeout failure, or a reply that is not HTTP, after retries. |
| `RateLimited` | HTTP 429/503 after retries, or `ArchiveClient` wait limit (> 5 s) exceeded. |
| `ServerError` | HTTP 5xx (other than 503), redirect loop, or non-converging ArcGIS paging. |
| `InvalidRequest` | Invalid arguments, non-HTTP(S) URL, blocked HTTPS-to-HTTP redirect, HTTP 400, ArcGIS error, or payload > 64 MiB. |
| `NotFound` | Missing archive file, retired URL or ArcGIS service path. |
| `FeedUnavailable` | `StaticFeedClient` only: SPC has not issued this product yet (normal outside active windows). |
| `ParseError` | Invalid JSON or geometry, stale or incomplete static Day 4-8 outlook, or allocation failure. |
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

See [CONTRIBUTING.md](CONTRIBUTING.md) to set up a dev environment and run checks, [RELEASING.md](RELEASING.md) for the release process and quality bar, and [SECURITY.md](SECURITY.md) for reporting vulnerabilities.

## License

[MIT](LICENSE)
