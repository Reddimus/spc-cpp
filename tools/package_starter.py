"""Package the registry quick start and a separate source preview for GitHub Pages."""

import hashlib
import json
from pathlib import Path
import re
import subprocess
from zipfile import ZipFile, ZipInfo


def git(*args):
    return subprocess.check_output(["git", *args], encoding="utf-8")


def encode(data):
    return json.dumps(data, indent=2) + "\n"


def quick_start(readme, source, *, preview=False):
    files = {}
    for name, language, marker in [("main.cpp", "cpp", "int main("),
                                   ("CMakeLists.txt", "cmake", "find_package(spc ")]:
        blocks = re.findall(rf"^```{language}\n(.*?)^```$", readme, re.M | re.S)
        matches = [block for block in blocks if marker in block]
        if len(matches) != 1:
            raise SystemExit(f"{source}: expected one {language} block containing {marker!r}")
        files[name] = matches[0]
    lookup = "include(spc.cmake)"
    if not preview:
        lookup = r"if(SPC_FETCH_SDK)\n    include(spc.cmake)\nelse()\n    \g<0>\nendif()"
    files["CMakeLists.txt"], count = re.subn(
        r"^find_package\(spc [0-9]+(?:\.[0-9]+){0,3} REQUIRED\)$",
        lookup, files["CMakeLists.txt"], flags=re.M,
    )
    if count != 1:
        raise SystemExit(f"{source}: expected one versioned find_package(spc) line")
    return files


def package(name, files):
    with ZipFile(output / f"{name}.zip", "w") as archive:
        for path, content in files.items():
            info = ZipInfo(f"{name}/{path}")
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            archive.writestr(info, content)


def hook(url, digest):
    return template.replace("@SPC_URL@", url).replace("@SPC_SHA512@", digest)


def presets(*, preview=False):
    options = {"CMAKE_BUILD_TYPE": "Release"}
    if not preview:
        options["SPC_FETCH_SDK"] = "ON"
    native = [{
        "name": "system",
        "condition": {"type": "notEquals", "lhs": "${hostSystemName}", "rhs": "Windows"},
        "binaryDir": "${sourceDir}/build-system",
        "cacheVariables": options,
    }, {
        "name": "windows",
        "condition": {"type": "equals", "lhs": "${hostSystemName}", "rhs": "Windows"},
        "binaryDir": "${sourceDir}/build-windows",
        "cacheVariables": {**options, "SPC_FETCH_CURL": "ON"},
    }]
    if not preview:
        native.append({
            "name": "vcpkg",
            "binaryDir": "${sourceDir}/build",
            "toolchainFile": "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake",
            "cacheVariables": {"CMAKE_BUILD_TYPE": "Release"},
        })
    return encode({"version": 3, "configurePresets": native})


entry = json.loads(Path("versions/s-/spc-cpp.json").read_bytes())["versions"][0]
pin = json.loads(Path("versions/baseline.json").read_bytes())["default"]["spc-cpp"]
if entry["git-tree"] != git("rev-parse", "HEAD:ports/spc-cpp").strip():
    raise SystemExit("Stale vcpkg port tree")
if pin["baseline"] != entry["version"] or pin["port-version"] != entry["port-version"]:
    raise SystemExit("Stale vcpkg baseline")

tag = "refs/tags/v" + entry["version"]
revision = git("rev-parse", "HEAD").strip()
preview = quick_start(Path("README.md").read_text(encoding="utf-8"), "README.md", preview=True)
released = quick_start(git("show", tag + ":README.md"), tag + ":README.md")
port = git("show", "HEAD:ports/spc-cpp/portfile.cmake")
hashes = re.findall(r'^[ \t]*REPO Reddimus/spc-cpp\s+REF "v\$\{VERSION\}"\s+'
                    r'SHA512 ([0-9a-f]{128})[ \t]*$', port, re.M)
if len(hashes) != 1:
    raise SystemExit("Expected one spc-cpp source hash in the vcpkg port")
template = Path(__file__).with_name("spc.cmake.in").read_text(encoding="utf-8")
fetch = hook(f"https://github.com/Reddimus/spc-cpp/archive/{tag}.tar.gz", hashes[0])
manifest = encode({
    "builtin-baseline": json.loads(Path("vcpkg.json").read_bytes())["builtin-baseline"],
    "dependencies": ["spc-cpp"],
    "vcpkg-configuration": {"registries": [{
        "kind": "git",
        "repository": "https://github.com/Reddimus/spc-cpp.git",
        "baseline": revision,
        "packages": ["spc-cpp"],
    }]},
})
output = Path("build-docs/html")
output.mkdir(parents=True, exist_ok=True)
(output / "spc.cmake").write_bytes(fetch.encode())
(output / "vcpkg.json").write_bytes(manifest.encode())
package("spc-starter", {
    **released,
    "CMakePresets.json": presets(),
    "spc.cmake": fetch,
    "vcpkg.json": manifest,
    "LICENSE": git("show", tag + ":LICENSE"),
})

filename = f"spc-{revision}.tar"
sdk = subprocess.check_output([
    "git", "-c", "tar.umask=0022", "-c", "core.autocrlf=false", "archive", "--format=tar",
    "--prefix=spc-cpp/", revision, "CMakeLists.txt", "LICENSE", "cmake", "include", "src",
])
package("spc-preview", {
    "main.cpp": git("show", revision + ":examples/static_feed.cpp"),
    "day4.geojson": git("show", revision + ":tests/fixtures/day4prob.nolyr.geojson"),
    "CMakeLists.txt": preview["CMakeLists.txt"],
    "CMakePresets.json": presets(preview=True),
    "spc.cmake": f"set(SPC_PREVIEW_SHA {revision})\n" + hook(
        '"${CMAKE_CURRENT_LIST_DIR}/' + filename + '"', hashlib.sha512(sdk).hexdigest()),
    filename: sdk,
    "LICENSE": git("show", revision + ":LICENSE"),
})
