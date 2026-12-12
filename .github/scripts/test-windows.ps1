$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
if (!$IsWindows -or $env:GITHUB_ACTIONS -ne 'true') { throw 'Requires a Windows Actions runner' }

$vcpkg = $env:VCPKG_INSTALLATION_ROOT
$baseline = (Get-Content vcpkg.json -Raw | ConvertFrom-Json).'builtin-baseline'
New-Item -ItemType Directory -Force .vcpkg-cache | Out-Null
git -C $vcpkg fetch --quiet --depth 1 origin $baseline
git -C $vcpkg checkout --quiet --detach $baseline
& "$vcpkg/bootstrap-vcpkg.bat" -disableMetrics
$toolchain = @('-A', 'x64', "-DCMAKE_TOOLCHAIN_FILE=$vcpkg/scripts/buildsystems/vcpkg.cmake",
               '-DVCPKG_TARGET_TRIPLET=x64-windows')
cmake -S . -B build @toolchain -DSPC_WARNINGS_AS_ERRORS=ON -DSPC_BUILD_CLI=ON
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure --parallel 4

$version = (Select-String '^CMAKE_PROJECT_VERSION:STATIC=' build/CMakeCache.txt).Line.Split('=')[1]
$tag = $env:SPC_PACKAGE_TAG ?? "v$version"
if ($tag -cnotmatch '^v\d+\.\d+\.\d+(-[a-zA-Z0-9.-]+)?$' -or $tag.Split('-')[0] -cne "v$version") {
    throw "Package tag $tag must match v$version"
}
$name = "spc-cpp-$($tag.Substring(1))-Windows-x86_64"
$stage = "$PWD/build/$name"
cmake --install build --config Release --prefix $stage
Copy-Item vcpkg.json $stage
Copy-Item tests/fixtures/arcgis_day2_categorical.geojson "$stage/sample.geojson"
Copy-Item build/Release/libcurl.dll, build/Release/z.dll "$stage/bin"
foreach ($port in 'curl', 'zlib') {
    Copy-Item "build/vcpkg_installed/x64-windows/share/$port/copyright" "$stage/share/licenses/spc-cpp/$port-LICENSE"
}

$packages = New-Item -ItemType Directory -Force "$env:RUNNER_TEMP/packages"
$zip = "$packages/$name.zip"
Compress-Archive -Path $stage -DestinationPath $zip
Rename-Item build built
$unpacked = "$env:RUNNER_TEMP/extracted SDK"
Expand-Archive $zip $unpacked
$prefix = "$unpacked/$name"
if (Test-Path "$prefix/include/glaze") { throw 'Unexpected Glaze headers' }
foreach ($file in 'LICENSE', 'glaze-LICENSE', 'curl-LICENSE', 'zlib-LICENSE') {
    if (!(Get-Item "$prefix/share/licenses/spc-cpp/$file").Length) { throw "Empty $file" }
}
$sample = & "$prefix/bin/spc-outlook.exe" -97.34 37.69 --file "$prefix/sample.geojson"
if ($sample -cnotcontains 'Matches: ENH') { throw "Unexpected saved outlook: $sample" }
$guided = 'file', "$prefix/missing.geojson", '181', '-97.34', '37.69', "$prefix/sample.geojson" |
    & "$prefix/bin/spc-outlook.exe" --guide
if ($guided -cnotcontains 'Highest match: Enhanced risk (ENH)') { throw "Unexpected guide: $guided" }

Copy-Item tests/consumer consumer -Recurse
Copy-Item "$prefix/vcpkg.json" consumer
cmake -S consumer -B downstream @toolchain "-DCMAKE_PREFIX_PATH:PATH=$prefix" "-DSPC_EXPECTED_VERSION=$version"
cmake --build downstream --config Release --parallel 4
& ./downstream/Release/spc_consumer.exe
