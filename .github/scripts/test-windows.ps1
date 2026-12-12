$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
if (!$IsWindows -or $env:GITHUB_ACTIONS -ne 'true') { throw 'Requires a Windows Actions runner' }
$preview = $env:SPC_PREVIEW_SHA
if ($preview -and $env:SPC_PACKAGE_TAG) { throw 'A preview cannot be a release package' }

$vcpkg = $env:VCPKG_INSTALLATION_ROOT
$baseline = (Get-Content vcpkg.json -Raw | ConvertFrom-Json).'builtin-baseline'
New-Item -ItemType Directory -Force .vcpkg-cache | Out-Null
git -C $vcpkg fetch --quiet --depth 1 origin $baseline
git -C $vcpkg checkout --quiet --detach $baseline
& "$vcpkg/bootstrap-vcpkg.bat" -disableMetrics
$platform, $cpu = switch ($env:RUNNER_ARCH) {
    'X64' { 'x64', 'x86_64' }
    'ARM64' { 'ARM64', 'aarch64' }
    default { throw "Unsupported architecture: $env:RUNNER_ARCH" }
}
$triplet = "$($platform.ToLowerInvariant())-windows"
$toolchain = @('-A', $platform, "-DCMAKE_TOOLCHAIN_FILE=$vcpkg/scripts/buildsystems/vcpkg.cmake")
$sdk = $toolchain + "-DVCPKG_TARGET_TRIPLET=$triplet"
cmake -S . -B build @sdk -DSPC_WARNINGS_AS_ERRORS=ON "-DSPC_PREVIEW_SHA=$preview"
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure --parallel 4

$version = (Select-String '^CMAKE_PROJECT_VERSION:STATIC=' build/CMakeCache.txt).Line.Split('=')[1]
$buildVersion = if ($preview) { "$version-preview.g$preview" } else { $version }
$tag = $env:SPC_PACKAGE_TAG ?? "v$buildVersion"
if ($tag -cnotmatch '^v\d+\.\d+\.\d+(-[a-zA-Z0-9.-]+)?$' -or $tag.Split('-')[0] -cne "v$version") {
    throw "Package tag $tag must match v$version"
}
cmake -S . -B portable @toolchain "-DVCPKG_TARGET_TRIPLET=$triplet-static" `
    -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded -DSPC_BUILD_TESTS=OFF `
    "-DSPC_PREVIEW_SHA=$preview" "-DSPC_BUILD_EXAMPLES:BOOL=$([bool]$preview)" `
    -DSPC_BUILD_CLI=ON -DSPC_WARNINGS_AS_ERRORS=ON
$targets = @('spc-outlook')
if ($preview) { $targets += 'example_static_feed' }
cmake --build portable --config Release --parallel 4 --target @targets

$name = "spc-cpp-$($tag.Substring(1))-Windows-$cpu"
$stage = "$PWD/build/$name"
cmake --install build --config Release --prefix $stage
Copy-Item vcpkg.json $stage
Copy-Item tests/fixtures/arcgis_day2_categorical.geojson "$stage/sample.geojson"
New-Item -ItemType Directory -Path "$stage/bin" | Out-Null
Copy-Item portable/Release/spc-outlook.exe "$stage/bin"
if ($preview) {
    Copy-Item portable/examples/Release/example_static_feed.exe "$stage/bin/spc-static-feed.exe"
    Copy-Item tests/fixtures/day4prob.nolyr.geojson "$stage/day4.geojson"
}
foreach ($port in 'curl', 'zlib') {
    Copy-Item "portable/vcpkg_installed/$triplet-static/share/$port/copyright" "$stage/share/licenses/spc-cpp/$port-LICENSE"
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
foreach ($binary in Get-ChildItem "$prefix/bin/*.exe") {
    $imports = & "$env:ProgramFiles/LLVM/bin/llvm-readobj.exe" --coff-imports $binary.FullName
    $dlls = $imports -match '^  Name: ' -replace '^  Name: ', ''
    if ($imports -notcontains "Arch: $cpu" -or $dlls -notcontains 'KERNEL32.dll' -or
        ($dlls -notmatch '^(advapi32|bcrypt|crypt32|iphlpapi|kernel32|normaliz|secur32|user32|wldap32|ws2_32)\.dll$')) {
        throw "Expected a standalone $cpu $binary. Imports: $dlls"
    }
}
if ($preview) {
    $feed = "$prefix/bin/spc-static-feed.exe"
    if ([string](& $feed --version) -cne $buildVersion) { throw 'Preview version mismatch' }
    [string]$day4 = & $feed "$prefix/day4.geojson"
    if ($day4 -cne 'Saved Day 4 (issued 2026-05-16 08:58:00 UTC): 15% contour over Tulsa') {
        throw "Unexpected Day 4 result: $day4"
    }
}
$cli = "$prefix/bin/spc-outlook.exe"
$sample = & $cli -97.34 37.69 --file "$prefix/sample.geojson"
if ($sample -cnotcontains 'Matches: ENH') { throw "Unexpected saved outlook: $sample" }
$guided = 'file', "$prefix/missing.geojson", '181', '-97.34', '37.69', "$prefix/sample.geojson" |
    & $cli --guide
if ($guided -cnotcontains 'Highest match: Enhanced risk (ENH)') { throw "Unexpected guide: $guided" }

Copy-Item tests/consumer consumer -Recurse
Copy-Item "$prefix/vcpkg.json" consumer
cmake -S consumer -B downstream @sdk "-DCMAKE_PREFIX_PATH:PATH=$prefix" "-DSPC_EXPECTED_VERSION=$version"
cmake --build downstream --config Release --parallel 4
& ./downstream/Release/spc_consumer.exe $buildVersion

if (!$env:SPC_PACKAGE_TAG) {
    $entry = (Get-Content versions/s-/spc-cpp.json -Raw | ConvertFrom-Json).versions[0]
    $ref = "refs/tags/v$($entry.version)"
    git fetch --quiet --no-tags --depth 1 origin "${ref}:${ref}"
    python tools/package_starter.py
    Expand-Archive build-docs/html/spc-starter.zip .
    $manifest = Get-Content spc-starter/vcpkg.json -Raw | ConvertFrom-Json
    $registry = $manifest.'vcpkg-configuration'.registries[0]
    if ((Get-FileHash spc-starter/vcpkg.json).Hash -ne (Get-FileHash build-docs/html/vcpkg.json).Hash -or
        $manifest.'builtin-baseline' -cne $baseline -or $registry.baseline -cne (git rev-parse HEAD) -or
        $registry.repository -cne 'https://github.com/Reddimus/spc-cpp.git') {
        throw 'Invalid starter manifest'
    }
    if ($env:GITHUB_REF -cne 'refs/heads/main' -or $env:GITHUB_REPOSITORY -cne 'Reddimus/spc-cpp') {
        $registry.repository = [uri]::new($PWD.Path).AbsoluteUri
        $manifest | ConvertTo-Json -Depth 10 | Set-Content spc-starter/vcpkg.json
    }
    $env:VCPKG_ROOT = $vcpkg
    cmake -S spc-starter --preset vcpkg -A $platform
    cmake --build spc-starter/build --config Release --parallel 4

    git archive --output=stable.zip "${ref}:tests/consumer"
    Expand-Archive stable.zip stable
    Copy-Item spc-starter/vcpkg.json stable
    cmake -S stable -B registry @sdk "-DSPC_EXPECTED_VERSION=$($entry.version)"
    foreach ($config in 'Debug', 'Release') {
        cmake --build registry --config $config --parallel 4
        & "./registry/$config/spc_consumer.exe"
    }
}
