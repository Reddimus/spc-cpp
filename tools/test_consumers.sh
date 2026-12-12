#!/usr/bin/env bash
# Build the README and the same executable and shared library both ways.
set -euo pipefail

source_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
scratch_dir=$(mktemp -d "${TMPDIR:-/tmp}/spc-consumer.XXXXXX")
trap 'rm -rf "$scratch_dir"' EXIT
readme="$source_dir/README.md"

documented_version=$(sed -nE 's/^find_package\(spc ([0-9.]+) REQUIRED\)$/\1/p' "$readme")
if [ -z "$documented_version" ]; then
  echo "README.md has no 'find_package(spc X.Y REQUIRED)' line" >&2
  exit 1
fi

version=$(sed -nE 's/^#define SPC_VERSION_(MAJOR|MINOR|PATCH) ([0-9]+)$/\2/p' \
  "$source_dir/include/spc/version.hpp" | paste -sd . -)
preview=${SPC_PREVIEW_SHA:-}
if [[ -n $preview && -n ${SPC_PACKAGE_TAG:-} ]]; then
  echo 'A preview cannot be a release package' >&2
  exit 1
fi
build_version=$version${preview:+-preview.g$preview}
tag=${SPC_PACKAGE_TAG:-v$build_version}
if [[ ${tag%%-*} != "v$version" || ! $tag =~ ^v[0-9.]+(-[a-zA-Z0-9.-]+)?$ ]]; then
  echo "Package tag must match v$version, optionally with a prerelease suffix" >&2
  exit 1
fi
if ! grep -Fqx "    GIT_TAG v$version" "$readme" && ! grep -Fqx "    GIT_TAG $tag" "$readme"; then
  echo "README.md's FetchContent snippet must pin GIT_TAG $tag" >&2
  exit 1
fi

# The first C++ block, the quick start. It needs the network, so it only
# compiles.
quick_start="$scratch_dir/quick_start.cpp"
awk '/^```cpp$/ { inside = 1; next } inside && /^```$/ { exit } inside' "$readme" >"$quick_start"
if ! grep -q 'int main' "$quick_start"; then
  echo "README.md's first C++ block is not a whole program" >&2
  exit 1
fi

platform="$(uname -s)-$(uname -m)"
set --
if [[ $(uname -s) == Darwin && -n ${SPC_PACKAGE_DIR:-} ]]; then
  platform=macos-universal
  set -- '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' -DCMAKE_OSX_DEPLOYMENT_TARGET=13.4
fi
cmake -S "$source_dir" -B "$scratch_dir/sdk" -DCMAKE_BUILD_TYPE=Release "$@" \
  -DCMAKE_INSTALL_PREFIX="$scratch_dir/prefix" -DSPC_BUILD_TESTS=OFF \
  -DSPC_PREVIEW_SHA="$preview" -DSPC_BUILD_EXAMPLES:BOOL="${preview:+ON}" \
  -DSPC_BUILD_CLI=ON -DSPC_WARNINGS_AS_ERRORS=ON
cmake --build "$scratch_dir/sdk" --parallel --target spc-outlook ${preview:+example_static_feed}
cmake --install "$scratch_dir/sdk"
if [[ -n $preview ]]; then
  cp "$scratch_dir/sdk/examples/example_static_feed" "$scratch_dir/prefix/bin/spc-static-feed"
  cp "$source_dir/tests/fixtures/day4prob.nolyr.geojson" "$scratch_dir/prefix/day4.geojson"
fi

if [ -e "$scratch_dir/prefix/include/glaze" ]; then
  echo "the install must not ship Glaze headers" >&2
  exit 1
fi

name="spc-cpp-${tag#v}-$platform"
archive="$scratch_dir/$name.tar.gz"
mv "$scratch_dir/sdk" "$scratch_dir/built"
mv "$scratch_dir/prefix" "$scratch_dir/$name"
cp "$source_dir/tests/fixtures/arcgis_day2_categorical.geojson" "$scratch_dir/$name/sample.geojson"
COPYFILE_DISABLE=1 tar -czf "$archive" -C "$scratch_dir" "$name"
mkdir "$scratch_dir/unpacked"
tar -xzf "$archive" -C "$scratch_dir/unpacked"
prefix="$scratch_dir/unpacked/$name"
cli="$prefix/bin/spc-outlook"
for license in LICENSE glaze-LICENSE; do
  test -s "$prefix/share/licenses/spc-cpp/$license"
done
if [[ $platform == macos-universal ]]; then
  for arch in arm64 x86_64; do
    for binary in "$prefix"/bin/* "$prefix"/lib/libspc_*.a; do
      lipo "$binary" -verify_arch "$arch"
      otool -arch "$arch" -l "$binary" | awk '$1 == "minos" { seen=1; if ($2 != "13.4") bad=1 } END { exit !seen || bad }'
    done
    for binary in "$prefix"/bin/*; do
      libs=$(otool -arch "$arch" -L "$binary")
      grep -q '/usr/lib/libcurl.4.dylib ' <<<"$libs"
      awk 'NR > 1 && $1 !~ /^\/(usr\/lib|System\/Library)\// { exit 1 }' <<<"$libs"
    done
  done
fi
if [[ -n $preview ]]; then
  feed="$prefix/bin/spc-static-feed"
  "$feed" --version | grep -Fx "$build_version"
  "$feed" "$prefix/day4.geojson" | grep -Fx 'Saved Day 4 (issued 2026-05-16 08:58:00 UTC): 15% contour over Tulsa'
fi
sample=$("$cli" -97.34 37.69 --file "$prefix/sample.geojson")
grep -F '2026-05-18 12:00Z to 2026-05-19 12:00Z' <<<"$sample"
grep -Fx 'Matches: ENH' <<<"$sample"
guided=$(printf 'file\n%s\n181\n-97.34\n37.69\n' "$prefix/sample.geojson" | "$cli" --guide)
grep -Fx 'Issued: 2026-05-17 06:00Z' <<<"$guided"
grep -Fx 'Highest match: Enhanced risk (ENH)' <<<"$guided"
grep -Fx 'Matches: ENH' <<<"$guided"
corrected=$(printf 'file\n%s\n-97.34\n37.69\n%s\n' "$readme" "$prefix/sample.geojson" | "$cli" --guide)
grep -Fx 'Matches: ENH' <<<"$corrected"
status=0
"$cli" --guide </dev/null 2>"$scratch_dir/error" || status=$?
[[ $status == 2 ]] && grep -q 'Cancelled' "$scratch_dir/error" || exit 1
status=0
"$cli" 181 37 --file "$prefix/sample.geojson" 2>"$scratch_dir/error" || status=$?
[[ $status == 2 ]] && grep -q 'Usage:' "$scratch_dir/error" || exit 1
status=0
"$cli" 0 0 --file "$readme" 2>"$scratch_dir/error" || status=$?
[[ $status == 1 ]] && grep -q '^ParseError:' "$scratch_dir/error" || exit 1

check_consumer() {
  local build="$scratch_dir/$1" expected=$2
  shift 2
  cmake -S "$source_dir/tests/consumer" -B "$build" -DSPC_QUICK_START="$quick_start" "$@"
  cmake --build "$build" --parallel
  "$build/spc_consumer" "$expected"
}
check_consumer installed "$build_version" "$@" -DCMAKE_PREFIX_PATH="$prefix" -DSPC_EXPECTED_VERSION="$documented_version"
check_consumer fetchcontent "$version" -DSPC_SOURCE_DIR="$source_dir"

if [[ -n ${SPC_PACKAGE_DIR:-} ]]; then
  mkdir -p "$SPC_PACKAGE_DIR"
  cp "$archive" "$SPC_PACKAGE_DIR/"
fi

echo "consumer checks passed ($build_version, find_package(spc $documented_version))"
