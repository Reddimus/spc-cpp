# Releasing

Pushing a `vX.Y.Z` (or `vX.Y.Z-*`) tag triggers `.github/workflows/release.yml`,
which verifies the version against `include/spc/version.hpp`, runs Linux, macOS,
and Windows build/test/consumer checks, extracts release notes from
`CHANGELOG.md`, and publishes the GitHub Release.

## Pre-release competitive quality bar

Right before cutting a new release, benchmark the release candidate against the
strongest real-world C++ weather/geospatial data clients and comparable CLI/SDK
libraries. The release target is **top 2 in every applicable category**, backed
by reproducible evidence:

- **Features:** SPC product coverage, parsing fidelity across edge-case
  bulletins, transport resilience, and CLI/library ergonomics.
- **Testing:** deterministic offline unit, fixture-hash (`make fixtures-check`),
  consumer (`make test-consumers`), and multi-platform tests without redundant
  bloat.
- **Documentation:** clear, accurate `README.md`, `CONTRIBUTING.md`, Doxygen
  reference (`make docs`), and runnable examples.
- **Visual aids:** use Mermaid diagrams, SVGs, images, or terminal GIFs/videos
  wherever they clarify architecture, data formats, or workflows as much as
  reasonably possible.
- **Time/space complexity and performance:** measured parser throughput, memory
  footprint, and latency via `make bench` under realistic feeds.
- **UI/UX, animations, and visual fidelity** *(where applicable to CLI output,
  generated docs, or rendered visual assets)*: clean layout, legible formatting,
  and consistent visual presentation.
- **User and contributor friendliness:** low-friction onboarding for both
  non-technical evaluators (clear purpose, install options such as Homebrew,
  quick start) and developers/contributors (build/test/lint shortcuts and clear
  module boundaries).
- **System design and architecture:** clean separation between parsing, domain
  models, HTTP transport, and CLI, with explicit error handling and minimal
  coupling.
- **Repository leanness and density:** high delivered value per line relative to
  total standing across the other categories—keep documentation, comments, and
  tests as short as reasonably possible without dropping real clarity or
  coverage.

Before every release, actively look for **new categories** relevant to the
project and refresh the list of **competitors and reference examples** so blind
spots do not accumulate across releases.

## Release checklist

1. Run local checks on the release candidate:

   ```sh
   make test
   make lint
   make lint-md
   make fixtures-check
   make test-consumers
   ```

2. Confirm `include/spc/version.hpp` (`SPC_VERSION_MAJOR/MINOR/PATCH`),
   `CMakeLists.txt`, and `CHANGELOG.md` (`## [X.Y.Z]`) match the target version.
3. Merge the release preparation pull request to `main` and confirm CI is green.
4. Tag and push `vX.Y.Z`:

   ```sh
   git tag -s vX.Y.Z -m "Release X.Y.Z"
   git push origin vX.Y.Z
   ```

5. Verify `.github/workflows/release.yml` publishes the expected assets. For a
   stable release, [update Homebrew and vcpkg](CONTRIBUTING.md#pull-requests-and-releasing).
