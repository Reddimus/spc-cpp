# Shortcuts over CMake. `make help` lists the targets.

BUILD_DIR := build
TIDY_DIR := build-tidy
CMAKE := cmake
NPROC := $(shell nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)
SOURCES = find src include tests examples benchmarks \( -name '*.cpp' -o -name '*.hpp' \) -print0
# The version bundled by the markdownlint-cli2-action pin in ci.yml, so local
# and CI lint agree. CI fails when the two differ.
MARKDOWNLINT := npx --yes markdownlint-cli2@0.24.2
# CI formats with clang-format 18, and other major versions format some lines
# differently, so lint and format refuse to run with another one.
CLANG_FORMAT := clang-format
CHECK_CLANG_FORMAT = $(CLANG_FORMAT) --version 2>/dev/null | grep -q 'version 18\.' || \
	{ echo "make lint and make format need clang-format 18; see CONTRIBUTING.md"; exit 1; }

.PHONY: all build debug configure configure-debug test test-consumers fixtures-check lint \
	test-tools lint-md format format-md tidy bench coverage docs pre-commit install-hooks clean help

all: build

configure:
	@$(CMAKE) -S . -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=Release $(CMAKE_ARGS)

configure-debug:
	@$(CMAKE) -S . -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=Debug $(CMAKE_ARGS)

build: configure
	@$(CMAKE) --build $(BUILD_DIR) -j$(NPROC)

debug: configure-debug
	@$(CMAKE) --build $(BUILD_DIR) -j$(NPROC)

test: build
	@ctest --test-dir $(BUILD_DIR) --output-on-failure --no-tests=error --parallel $(NPROC)

test-consumers:
	@./tools/test_consumers.sh

# Each fixture must match its digest and be listed exactly once. Dotfiles, such
# as a Finder .DS_Store, are not fixtures.
fixtures-check:
	@shasum -a 256 --strict --quiet -c tests/fixtures/SHA256SUMS
	@{ find tests/fixtures -type f ! -path '*/.*' ! -path tests/fixtures/README.md \
		! -path tests/fixtures/SHA256SUMS; sed 's/^[0-9a-f]\{64\}  //' tests/fixtures/SHA256SUMS; } | \
		LC_ALL=C sort | uniq -c | awk '$$1 != 2 { sub(/^ *[0-9]+ /, ""); bad = 1; \
		print "not listed exactly once in tests/fixtures/SHA256SUMS: " $$0 } END { exit bad }'

lint:
	@$(CHECK_CLANG_FORMAT)
	@$(SOURCES) | xargs -0 $(CLANG_FORMAT) --dry-run --Werror
	@python3 tools/cpp_auto_audit.py

# Tests for the scripts in tools/, kept out of lint so the commit hook is fast.
test-tools:
	@python3 tools/test_install_hooks.py
	@python3 tools/test_cpp_auto_audit.py
	@python3 tools/test_package_starter.py
	@python3 -B tools/test_verify_download.py

lint-md:
	$(MARKDOWNLINT) "**/*.md"

format:
	@$(CHECK_CLANG_FORMAT)
	@$(SOURCES) | xargs -0 $(CLANG_FORMAT) -i

format-md:
	$(MARKDOWNLINT) --fix "**/*.md"

# API reference in build-docs/html. Any Doxygen warning, such as an undocumented
# public symbol, fails it. CI uses Ubuntu 24.04's Doxygen (1.9.8).
docs:
	@doxygen docs/Doxyfile
	@echo "Reference: build-docs/html/index.html"

# Compile the libraries with clang-tidy 18. CONTRIBUTING.md shows how on macOS.
tidy:
	@$(CMAKE) -S . -B $(TIDY_DIR) -DCMAKE_BUILD_TYPE=Debug -DSPC_ENABLE_CLANG_TIDY=ON \
		-DSPC_BUILD_TESTS=OFF -DSPC_BUILD_EXAMPLES=OFF $(CMAKE_ARGS)
	@$(CMAKE) --build $(TIDY_DIR) -j$(NPROC)

# Release build in build-bench, without tests and examples.
bench:
	@$(CMAKE) -S . -B build-bench -DCMAKE_BUILD_TYPE=Release -DSPC_BUILD_BENCHMARKS=ON \
		-DSPC_BUILD_TESTS=OFF -DSPC_BUILD_EXAMPLES=OFF $(CMAKE_ARGS)
	@$(CMAKE) --build build-bench -j$(NPROC)
	@./build-bench/benchmarks/spc_benchmarks $(BENCH_ARGS)

# lcov 2.0 rejects the function end lines GCC 15 records for some GoogleTest
# macros in the test files.
coverage:
	@$(CMAKE) -S . -B build-coverage -DCMAKE_BUILD_TYPE=Debug -DSPC_ENABLE_COVERAGE=ON
	@$(CMAKE) --build build-coverage -j$(NPROC)
	@ctest --test-dir build-coverage --output-on-failure --no-tests=error
	@lcov --capture --directory build-coverage --output-file build-coverage/coverage.info \
		--include '$(CURDIR)/src/*' --include '$(CURDIR)/include/*'
	@genhtml build-coverage/coverage.info --output-directory build-coverage/report
	@echo "Report: build-coverage/report/index.html"

pre-commit: format lint

install-hooks:
	@hook="$$(git rev-parse --git-path hooks)/pre-commit"; \
	if [ -f "$$hook" ]; then \
        case "$$(cat "$$hook")" in \
            "$$(printf '#!/bin/sh\nexec make lint')"|"$$(printf '#!/bin/sh\nexec make pre-commit')") ;; \
            *) echo "$$hook already exists; not replacing it"; exit 1 ;; \
        esac; \
    fi; \
	mkdir -p "$$(dirname "$$hook")" && printf '#!/bin/sh\nexec make lint\n' > "$$hook" && \
	chmod +x "$$hook" && echo "Installed $$hook (runs make lint)"

# Run an example: make run-static_feed, run-arcgis, run-fire_weather,
# run-archive, run-watches, or run-parse_outlook.
run-%: build
	@./$(BUILD_DIR)/examples/example_$*

clean:
	@rm -rf $(BUILD_DIR) build-*

help:
	@echo "make build           Release build (CMAKE_ARGS=... adds CMake options)"
	@echo "make debug           Debug build"
	@echo "make test            Build, then run the unit tests"
	@echo "make lint            clang-format 18 check and the auto audit"
	@echo "make test-tools      Test the scripts in tools/"
	@echo "make lint-md         Markdown lint"
	@echo "make docs            API reference; fails on undocumented symbols (needs Doxygen)"
	@echo "make fixtures-check  Verify tests/fixtures/SHA256SUMS"
	@echo "make test-consumers  Build installed and FetchContent consumers"
	@echo "make tidy            Compile the libraries with clang-tidy"
	@echo "make bench           Run the benchmarks (BENCH_ARGS=... passes flags)"
	@echo "make format          Format C++ in place"
	@echo "make format-md       Fix Markdown lint findings in place"
	@echo "make coverage        HTML coverage report (needs lcov)"
	@echo "make install-hooks   Check format and lint before each commit"
	@echo "make run-<example>   Run an example, e.g. make run-arcgis"
	@echo "make clean           Remove build directories"
