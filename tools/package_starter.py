"""Package the registry release's quick start for GitHub Pages."""

import json
from pathlib import Path
import re
import subprocess
from zipfile import ZipFile, ZipInfo


def git(*args):
    return subprocess.check_output(["git", *args], encoding="utf-8")


def encode(data):
    return json.dumps(data, indent=2) + "\n"


def quick_start(readme, source):
    files = {}
    for name, language, marker in [("main.cpp", "cpp", "int main("),
                                   ("CMakeLists.txt", "cmake", "find_package(spc ")]:
        blocks = re.findall(rf"^```{language}\n(.*?)^```$", readme, re.M | re.S)
        matches = [block for block in blocks if marker in block]
        if len(matches) != 1:
            raise SystemExit(f"{source}: expected one {language} block containing {marker!r}")
        files[name] = matches[0]
    files["CMakeLists.txt"], count = re.subn(
        r"^find_package\(spc [0-9]+(?:\.[0-9]+){0,3} REQUIRED\)$",
        r"if(SPC_FETCH_SDK)\n    include(spc.cmake)\nelse()\n    \g<0>\nendif()",
        files["CMakeLists.txt"], flags=re.M,
    )
    if count != 1:
        raise SystemExit(f"{source}: expected one versioned find_package(spc) line")
    return files


entry = json.loads(Path("versions/s-/spc-cpp.json").read_bytes())["versions"][0]
pin = json.loads(Path("versions/baseline.json").read_bytes())["default"]["spc-cpp"]
if entry["git-tree"] != git("rev-parse", "HEAD:ports/spc-cpp").strip():
    raise SystemExit("Stale vcpkg port tree")
if pin["baseline"] != entry["version"] or pin["port-version"] != entry["port-version"]:
    raise SystemExit("Stale vcpkg baseline")

tag = "refs/tags/v" + entry["version"]
quick_start(Path("README.md").read_text(encoding="utf-8"), "README.md")
released = quick_start(git("show", tag + ":README.md"), tag + ":README.md")
port = git("show", "HEAD:ports/spc-cpp/portfile.cmake")
hashes = re.findall(r'^[ \t]*REPO Reddimus/spc-cpp\s+REF "v\$\{VERSION\}"\s+'
                    r'SHA512 ([0-9a-f]{128})[ \t]*$', port, re.M)
if len(hashes) != 1:
    raise SystemExit("Expected one spc-cpp source hash in the vcpkg port")
template = Path(__file__).with_name("spc.cmake.in").read_text(encoding="utf-8")
fetch = template.replace("@SPC_REF@", tag).replace("@SPC_SHA512@", hashes[0])
manifest = encode({
    "builtin-baseline": json.loads(Path("vcpkg.json").read_bytes())["builtin-baseline"],
    "dependencies": ["spc-cpp"],
    "vcpkg-configuration": {"registries": [{
        "kind": "git",
        "repository": "https://github.com/Reddimus/spc-cpp.git",
        "baseline": git("rev-parse", "HEAD").strip(),
        "packages": ["spc-cpp"],
    }]},
})
presets = encode({
    "version": 3,
    "configurePresets": [{
        "name": "system",
        "condition": {"type": "notEquals", "lhs": "${hostSystemName}", "rhs": "Windows"},
        "binaryDir": "${sourceDir}/build-system",
        "cacheVariables": {"CMAKE_BUILD_TYPE": "Release", "SPC_FETCH_SDK": "ON"},
    }, {
        "name": "windows",
        "condition": {"type": "equals", "lhs": "${hostSystemName}", "rhs": "Windows"},
        "binaryDir": "${sourceDir}/build-windows",
        "cacheVariables": {"CMAKE_BUILD_TYPE": "Release", "SPC_FETCH_SDK": "ON", "SPC_FETCH_CURL": "ON"},
    }, {
        "name": "vcpkg",
        "binaryDir": "${sourceDir}/build",
        "toolchainFile": "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake",
        "cacheVariables": {"CMAKE_BUILD_TYPE": "Release"},
    }],
})
output = Path("build-docs/html")
output.mkdir(parents=True, exist_ok=True)
(output / "spc.cmake").write_bytes(fetch.encode())
(output / "vcpkg.json").write_bytes(manifest.encode())
with ZipFile(output / "spc-starter.zip", "w") as archive:
    for name, content in {
        **released,
        "CMakePresets.json": presets,
        "spc.cmake": fetch,
        "vcpkg.json": manifest,
        "LICENSE": git("show", tag + ":LICENSE"),
    }.items():
        info = ZipInfo("spc-starter/" + name)
        info.create_system = 3
        info.external_attr = 0o100644 << 16
        archive.writestr(info, content)
