# Contributing

Thanks for helping improve `spc-cpp`! Please report security vulnerabilities privately as described in [SECURITY.md](SECURITY.md) rather than opening a public issue.

## Quick setup

```bash
git clone https://github.com/Reddimus/spc-cpp.git
cd spc-cpp

# Ubuntu 24.04
sudo apt install build-essential cmake clang-format libcurl4-openssl-dev libssl-dev

# macOS (Xcode command-line tools provide Apple Clang and libcurl)
# CI formats with clang-format 18; open a new shell after ensurepath.
brew install cmake pipx
pipx ensurepath
pipx install clang-format==18.1.8

make test
make install-hooks   # optional: runs make lint before each commit
```

Run `make help` to see all available build, test, lint, and benchmark targets.

## Windows 11 and Ubuntu on WSL

Run these commands from the repository root. Each platform needs its own build directory.

### Windows 11 or later (x64)

Install **Desktop development with C++**, Git, Python 3 and Ninja. For a source
build, use Visual Studio 2022 17.14+ with CMake 3.28+ or Visual Studio 2026
with CMake 4.2+. The [prebuilt SDK](README.md#platform-notes) requires VS 2026.

From Start, open **x64 Native Tools Command Prompt** for your Visual Studio
version and run `powershell -NoProfile`. Check that `$env:VSCMD_ARG_TGT_ARCH`
prints `x64` and `cl` reports version 19.44 or newer for x64.
If `cmake --version` selects an older bundled copy, put the newer CMake
`bin` directory first on `PATH` in that shell.

Use a dedicated [vcpkg](https://github.com/microsoft/vcpkg) checkout. To match
[Windows CI](.github/scripts/test-windows.ps1), run this once from the project
root with an unused directory. Bootstrap after selecting the manifest baseline
so the executable can read that revision's port metadata.

```powershell
$baseline = (Get-Content vcpkg.json -Raw | ConvertFrom-Json).'builtin-baseline'
$env:VCPKG_ROOT = "$env:USERPROFILE\vcpkg-$($baseline.Substring(0, 8))"
git clone --no-checkout --depth 1 https://github.com/microsoft/vcpkg.git "$env:VCPKG_ROOT"
git -C "$env:VCPKG_ROOT" fetch --depth 1 origin $baseline
git -C "$env:VCPKG_ROOT" checkout --detach $baseline
& "$env:VCPKG_ROOT\bootstrap-vcpkg.bat"
```

In a new shell, set `$env:VCPKG_ROOT` to that same directory before configuring.
CMake installs dependencies from `vcpkg.json` on the first configure.

```powershell
cmake -S . -B build-windows -G Ninja -DCMAKE_BUILD_TYPE=Release `
  "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows -DSPC_BUILD_CLI=ON
cmake --build build-windows --parallel 4
ctest --test-dir build-windows --output-on-failure
```

### Ubuntu on WSL 2

Use Ubuntu 24.04 or 26.04 with GCC 13+ and CMake 3.28+. Clone with Linux Git
under `~/src` and run the commands in Ubuntu.

```bash
sudo apt update
sudo apt install build-essential git cmake ninja-build pkg-config python3 \
  libcurl4-openssl-dev libssl-dev locales
sudo locale-gen de_DE.UTF-8  # Include the locale tests
cmake -S . -B build-wsl -G Ninja -DCMAKE_BUILD_TYPE=Release -DSPC_BUILD_CLI=ON
cmake --build build-wsl --parallel 4
ctest --test-dir build-wsl --output-on-failure
```

## Project layout

```mermaid
flowchart LR
    Core["spc_core: Error, RateLimiter, Retry, Geometry"] --> Http["spc_http: HttpClient + libcurl"]
    Core --> Models["spc_models: Product Parsers"]
    Http --> Api["spc_api: ArcGISClient, StaticFeedClient, ArchiveClient"]
    Models --> Api
    Api --> Umbrella["spc::spc"]
    Glaze[("Glaze (private)")] -.-> Core
    Glaze -.-> Models
    Glaze -.-> Api
```

Glaze, the JSON library, is linked privately into `spc_core`, `spc_models`, and `spc_api`. Only `src/` includes it, never a public `include/` header, and `make test-consumers` checks that an install ships none of its headers.

## Checks to run before pushing

CI runs unit tests and checks the extracted SDK and command on Linux, macOS, and Windows. Linux and macOS also test FetchContent. Lint and fixture checks run on Linux:

```bash
make test             # Release build + unit, parity, and golden tests
make lint             # clang-format 18 check + explicit-type audit
make test-tools       # Tests for the scripts in tools/
make lint-md          # Markdown lint (requires Node.js)
make fixtures-check   # Verify tests/fixtures/SHA256SUMS
make test-consumers   # Unpack and test the CLI, find_package, FetchContent and Quick Start
make docs             # API reference; fails on undocumented public symbols (requires Doxygen and Python 3)
```

You can also run sanitizers, libFuzzer targets, and `clang-tidy` locally:

```bash
make test BUILD_DIR=build-asan CMAKE_ARGS=-DSPC_ENABLE_SANITIZERS=ON
make test BUILD_DIR=build-tsan CMAKE_ARGS=-DSPC_ENABLE_THREAD_SANITIZER=ON
make tidy
```

`make test` replays `tests/fuzz/corpus/` through every parser entrypoint deterministically. To run coverage-guided fuzzing with LLVM Clang (`libclang-rt` / libFuzzer, not Apple Clang):

```bash
# Ubuntu 24.04 (install clang-19 libclang-rt-19-dev); on macOS use "$(brew --prefix llvm)/bin/clang++"
cmake -S . -B build-fuzz -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=clang++-19 \
  -DSPC_ENABLE_SANITIZERS=ON -DSPC_BUILD_FUZZERS=ON -DSPC_BUILD_TESTS=OFF -DSPC_BUILD_EXAMPLES=OFF
cmake --build build-fuzz --parallel
mkdir -p build-fuzz/corpus
./build-fuzz/tests/fuzz/spc_fuzz_arcgis build-fuzz/corpus tests/fuzz/corpus -max_total_time=30
```

Available fuzzer binaries in `build-fuzz/tests/fuzz/`: `spc_fuzz_arcgis`, `spc_fuzz_categorical_map`, and `spc_fuzz_day4_8`. Pass a writable scratch directory first so `tests/fuzz/corpus` stays clean.

`make tidy` needs clang-tidy 18, which CI runs on Ubuntu 24.04. LLVM 18 does not build against current macOS SDKs, so on a Mac run it in a container:

```bash
docker run --rm -v "$PWD:/src:ro" -w /src ubuntu:24.04 bash -c '
  apt-get update && apt-get install -y --no-install-recommends build-essential \
    ca-certificates clang-18 clang-tidy-18 libc++-18-dev libc++abi-18-dev \
    libcurl4-openssl-dev cmake &&
  make tidy TIDY_DIR=/tmp/tidy CMAKE_ARGS="-DCMAKE_CXX_COMPILER=clang++-18 \
    -DCMAKE_CXX_FLAGS=-stdlib=libc++ -DSPC_CLANG_TIDY_EXECUTABLE=/usr/bin/clang-tidy-18"'
```

## Coding conventions

- **Formatting:** Tabs, 100 columns, enforced by `.clang-format` (`make format` applies it using `clang-format` 18).
- **Explicit types:** `tools/cpp_auto_audit.py` permits `auto` only for iterators, structured bindings, and lambdas (mark rare exceptions with `// auto-ok`).
- **No exceptions across client boundaries:** Public client methods return `spc::Result<T>` and never throw on network or parse errors.
- **Stable parser behavior:** Keep key-case fallbacks (`LABEL`/`label`/`dn`), numeric-string parsing and product-specific label mappers. The payloads in `tests/golden/` keep outer rings only. `CategoricalMap` and `Day48Map` retain GeoJSON holes.
- **Offline unit tests:** Test clients through `HttpTransport` or the loopback servers in [`tests/support/`](tests/support/); unit tests never hit the network.
- **Live feeds:** If NOAA renumbers ArcGIS layers, update `kLayers` in [`src/api/client.cpp`](src/api/client.cpp) and [`tests/fixtures/arcgis_layers_2026-09-03.json`](tests/fixtures/arcgis_layers_2026-09-03.json) together, then run `python3 tools/verify_arcgis_metadata.py`. The [daily workflow](.github/workflows/live.yml) also runs the examples and checks that Day 4-8 files are less than 24 hours old, even when SPC draws no areas.

## Writing PRs, docs, and comments

Write every pull request description, document, and code comment for a contributor, reviewer, or user reading it for the first time:

- **Clear and concise:** Keep writing easy to follow and as short as reasonably possible without sacrificing quality.
- **Explain why:** Comment *why* a choice exists rather than repeating what the code does; leave history to git commits and [`CHANGELOG.md`](CHANGELOG.md).
- **Use visual aids:** Include images, GIFs, videos, or Mermaid diagrams whenever they help explain architecture, flows, or behavior.
- **Keep context public:** Omit details that are only local to your machine or private workflow unless they are directly relevant to the text.

## Fixtures and golden tests

When adding or editing captured payloads in [`tests/fixtures/`](tests/fixtures/), document the source in [`tests/fixtures/README.md`](tests/fixtures/README.md), update checksums, and add or update the matching golden snapshot:

```bash
# Update fixture checksums
find tests/fixtures -type f ! -path '*/.*' ! -path tests/fixtures/README.md \
  ! -path tests/fixtures/SHA256SUMS -exec shasum -a 256 {} + |
  LC_ALL=C sort -k 2 > tests/fixtures/SHA256SUMS
make fixtures-check

# Update golden snapshots when an output change is intentional, then inspect the diff
cmake --build build
SPC_UPDATE_GOLDEN=1 ./build/tests/spc_tests --gtest_filter='Parsers/Golden.*'
git diff tests/golden
```

## Benchmarks

`make bench` runs Google Benchmark in `build-bench` (`BENCH_ARGS=--benchmark_filter=BM_Parse` filters cases). It reports warm heap stats and, on macOS, instructions. CI allows one allocation for `BM_LabelsAt/Wichita` and none for `BM_ProbabilityAt/Day4`. For timing comparisons, use interleaved repetitions and `compare.py` (requires `numpy` and `scipy`):

```bash
args="--benchmark_repetitions=10 --benchmark_enable_random_interleaving=true"
git switch main && make bench BENCH_ARGS="$args --benchmark_out=build-bench/main.json"
git switch my-branch && make bench BENCH_ARGS="$args --benchmark_out=build-bench/branch.json"
python3 build-bench/_deps/benchmark-src/tools/compare.py benchmarks \
  build-bench/main.json build-bench/branch.json
```

## Pull requests and releasing

```mermaid
flowchart LR
    PR["Branch + PR (Conventional Title)"] --> CI["All CI Jobs Green"]
    CI --> Merge["Squash-Merge to main"]
    Merge --> Bump["Release PR: version.hpp, CHANGELOG, README"]
    Bump --> Tag["Signed Tag vX.Y.Z -> GitHub Release"]
    Tag --> Docs["API Reference at /vX.Y.Z/"]
```

- **Pull requests:** Branch from `main`, use a conventional-commit title (e.g., `fix(api): ...`), record user-visible changes under `[Unreleased]` in [`CHANGELOG.md`](CHANGELOG.md), and ensure CI passes before squash-merging.
- **C++ starters:** Fetch the registry release tag, then run `python3 tools/package_starter.py` in a clean checkout. `build-docs/html` gets the release quick start (SDK hash from the port), `spc.cmake`, `vcpkg.json` and a preview with SDK sources and `static_feed.cpp` from `HEAD`. Update the Windows curl pin in [`tools/spc.cmake.in`](tools/spc.cmake.in) from a [verified archive](https://curl.se/docs/verify.html). Docs builds both ZIPs and runs the saved example on Ubuntu and Windows.
- **Preview downloads:** CI signs five native archives and both source ZIPs together. Pages checks all seven names, hashes and the commit. Release and manual rebuilds reuse the deployed files. After `main` deploys, dispatch Docs to run the Windows downloads against saved, live and archived maps.
- **Pinned preview:** To retain a build, verify the deployed `downloads.sha256` against the CI bundle and commit it as `docs/previews/<full-commit>.sha256` while that build is still live. Docs copies the files from the rolling site once, then from `previews/<full-commit>/`. A missing or mismatched set stops publication. Keep a backup of the archives and bundle. Update the README and [source pin](cmake/spc-preview.cmake) together.
- **Releasing:**
  1. Open a PR updating [`include/spc/version.hpp`](include/spc/version.hpp), dating a `[X.Y.Z] - YYYY-MM-DD` section in [`CHANGELOG.md`](CHANGELOG.md), and updating `GIT_TAG` (and `find_package` on minor bumps) in [`README.md`](README.md). Link only published assets. Verify with `make test-consumers`.
  2. After merging, tag `main` (`git tag -s vX.Y.Z -m "Release X.Y.Z" && git push origin vX.Y.Z`). The workflow validates the version, tests the archives and publishes them with the changelog notes. Check `SHA256SUMS`. With `provenance.jsonl` beside each archive, run `python3 tools/verify_download.py FILENAME COMMIT --tag vX.Y.Z` against the tagged commit. Check the API reference at `https://reddimus.github.io/spc-cpp/vX.Y.Z/`.
  3. After a stable release, update the URL and SHA-256 in [the Homebrew formula](Formula/spc-cpp.rb) from the published macOS archive and `SHA256SUMS`, and update the stable download links, `SHA256SUMS`, and `provenance.jsonl` references in [`README.md`](README.md). CI installs the formula and runs the saved example on Intel.
  4. In the same PR, update [the vcpkg port](ports/spc-cpp) with the release version and source archive SHA-512. Keep Glaze pinned to the release's version. Stage the port and use `git write-tree --prefix=ports/spc-cpp/` for the new `git-tree` in `versions/s-/spc-cpp.json`. Prepend the entry, retain previous versions and update `versions/baseline.json`. For packaging-only changes, increment `port-version` instead.
- **Private vulnerability reporting:** Keep GitHub private vulnerability reporting enabled under repository Security settings (`gh api repos/Reddimus/spc-cpp/private-vulnerability-reporting`).
