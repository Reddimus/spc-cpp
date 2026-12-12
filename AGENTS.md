# spc-cpp development guide

## Required gates

Run `make test`, `make lint`, `make lint-md`, `make fixtures-check`, and
`make test-consumers` before review. `make lint` requires `clang-format` 18;
`make lint-md` uses `markdownlint-cli2`. User-visible changes also require a
`CHANGELOG.md` entry. See [CONTRIBUTING.md](CONTRIBUTING.md) for platform setup
and sanitizer/tidy targets.

## PRs, docs, and comments

- Keep pull requests, documentation, and comments clear, scannable, and as short
  as reasonably possible without sacrificing accuracy or test coverage.
- Include images, SVGs, GIFs, videos, or Mermaid diagrams whenever they serve as
  helpful visual aids.
- Omit local-only context (machine names, scratch paths, or session state).

## Pre-release council

Right before creating a new release (or when running the `council` skill),
evaluate the frozen candidate against every applicable category in
[RELEASING.md](RELEASING.md) (plus newly identified categories) and benchmark it
against real-world peer weather/C++ clients using frozen, reproducible evidence.

- **Panel and effort:** Use two independent read-only judges—the current model
  and a model from another family (falling back to the same family one tier down
  if unavailable). Run at `medium` effort until top 2 in every applicable
  category is reached, then re-verify with both judges at `xhigh`.
- **Attribution and privacy:** Keep council briefs, evidence bundles, and
  verdicts private (outside Git). Do not add council score tables, model names,
  or tool attribution to commit messages, pull requests, or repository files
  (this overrides the `council` skill's default PR score table).
