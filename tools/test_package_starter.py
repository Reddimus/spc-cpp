import hashlib
import json
import os
from pathlib import Path
import runpy
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile


SCRIPT = Path(__file__).resolve().with_name("package_starter.py")
FIND = "find_package(spc 1.2.0 REQUIRED)"
DIGEST = "ab" * 64
PORT = 'REPO Reddimus/spc-cpp\n    REF "v${VERSION}"\n    SHA512 ' + DIGEST + "\n"


class StarterTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.addCleanup(os.chdir, Path.cwd())
        os.chdir(directory.name)
        Path("versions/s-").mkdir(parents=True)
        Path("versions/s-/spc-cpp.json").write_bytes(
            b'{"versions":[{"version":"1.2.3","port-version":0,"git-tree":"tree"}]}')
        Path("versions/baseline.json").write_bytes(b'{"default":{"spc-cpp":{"baseline":"1.2.3","port-version":0}}}')
        Path("vcpkg.json").write_bytes(b'{"builtin-baseline":"builtin"}')
        Path("README.md").write_bytes((SCRIPT.parents[1] / "README.md").read_bytes())

    def package(self, port=PORT, find=FIND):
        sources = {
            "HEAD:ports/spc-cpp": "tree",
            "HEAD:ports/spc-cpp/portfile.cmake": port + "REPO stephenberry/glaze\nREF v9\nSHA512 " + "f" * 128,
            "refs/tags/v1.2.3:README.md": f"```cpp\nint main() {{}}\n```\n```cmake\n{find}\n```",
            "refs/tags/v1.2.3:LICENSE": "license",
            "HEAD": "head",
            "head:examples/static_feed.cpp": "preview app",
            "head:tests/fixtures/day4prob.nolyr.geojson": "saved day 4",
            "head:LICENSE": "preview license",
        }

        def read(args, encoding=None):
            if "archive" in args:
                self.assertIn("tar.umask=0022", args)
                self.assertIn("core.autocrlf=false", args)
                self.assertEqual(args[args.index("head") + 1:], ["CMakeLists.txt", "LICENSE", "cmake", "include", "src"])
                return b"source tar"
            return sources[args[-1]]

        with patch("subprocess.check_output", side_effect=read):
            runpy.run_path(str(SCRIPT))

    def test_preview_uses_only_bundled_sdk(self):
        self.package()
        with ZipFile("build-docs/html/spc-preview.zip") as archive:
            self.assertEqual(archive.read("spc-preview/main.cpp"), b"preview app")
            self.assertEqual(archive.read("spc-preview/day4.geojson"), b"saved day 4")
            self.assertEqual(archive.read("spc-preview/LICENSE"), b"preview license")
            names = ["main.cpp", "day4.geojson", "CMakeLists.txt", "CMakePresets.json", "spc.cmake", "spc-head.tar", "LICENSE"]
            self.assertCountEqual(archive.namelist(), ["spc-preview/" + name for name in names])
            presets = json.loads(archive.read("spc-preview/CMakePresets.json"))["configurePresets"]
            self.assertEqual([preset["name"] for preset in presets], ["system", "windows"])
            system, windows = presets
            self.assertEqual(system["cacheVariables"], {"CMAKE_BUILD_TYPE": "Release"})
            self.assertEqual(windows["cacheVariables"], {"CMAKE_BUILD_TYPE": "Release", "SPC_FETCH_CURL": "ON"})
            cmake = archive.read("spc-preview/CMakeLists.txt")
            self.assertIn(b"include(spc.cmake)", cmake)
            self.assertNotIn(b"find_package(spc", cmake)
            hook = archive.read("spc-preview/spc.cmake").decode()
            self.assertNotIn("Reddimus/spc-cpp/archive", hook)
            self.assertIn("set(SPC_PREVIEW_SHA head)", hook)
            self.assertIn('URL "${CMAKE_CURRENT_LIST_DIR}/spc-head.tar"', hook)
            source = archive.read("spc-preview/spc-head.tar")
            self.assertEqual(source, b"source tar")
            self.assertIn("URL_HASH SHA512=" + hashlib.sha512(source).hexdigest(), hook)

    def test_release_contents(self):
        self.package()
        output = Path("build-docs/html")
        with ZipFile(output / "spc-starter.zip") as archive:
            names = ["main.cpp", "CMakeLists.txt", "CMakePresets.json", "spc.cmake", "vcpkg.json", "LICENSE"]
            self.assertCountEqual(archive.namelist(), ["spc-starter/" + name for name in names])
            for entry in archive.infolist():
                self.assertEqual(entry.external_attr >> 16, 0o100644)
            for name in ("spc.cmake", "vcpkg.json"):
                self.assertEqual(archive.read("spc-starter/" + name), (output / name).read_bytes())
            self.assertEqual(archive.read("spc-starter/main.cpp"), b"int main() {}\n")
            cmake = archive.read("spc-starter/CMakeLists.txt").decode()
            self.assertIn("include(spc.cmake)", cmake)
            self.assertIn(FIND, cmake)
            presets = json.loads(archive.read("spc-starter/CMakePresets.json"))["configurePresets"]
            self.assertEqual([preset["name"] for preset in presets], ["system", "windows", "vcpkg"])
            self.assertEqual(len({preset["binaryDir"] for preset in presets}), 3)
            system, windows, vcpkg = presets
            self.assertEqual(system["cacheVariables"]["SPC_FETCH_SDK"], "ON")
            self.assertEqual(system.get("condition"),
                             {"type": "notEquals", "lhs": "${hostSystemName}", "rhs": "Windows"})
            self.assertEqual(windows.get("condition"),
                             {"type": "equals", "lhs": "${hostSystemName}", "rhs": "Windows"})
            self.assertNotIn("toolchainFile", windows)
            self.assertEqual(windows["cacheVariables"]["SPC_FETCH_SDK"], "ON")
            self.assertEqual(windows["cacheVariables"]["SPC_FETCH_CURL"], "ON")
            for preset in (system, vcpkg):
                self.assertNotIn("SPC_FETCH_CURL", preset["cacheVariables"])
        hook = (output / "spc.cmake").read_text(encoding="utf-8")
        self.assertNotIn("SPC_PREVIEW_SHA", hook)
        self.assertRegex(hook, r"URL https://curl\.se/download/curl-[\d.]+\.tar\.xz\s+URL_HASH SHA512=[0-9a-f]{128}\s")
        self.assertIn("URL https://github.com/Reddimus/spc-cpp/archive/refs/tags/v1.2.3.tar.gz", hook)
        self.assertIn("URL_HASH SHA512=" + DIGEST, hook)
        self.assertIn("DOWNLOAD_EXTRACT_TIMESTAMP FALSE", hook)

    def test_rejects_bad_source_pin(self):
        for port in ("", PORT[:-2] + "\n", PORT * 2, "# " + PORT, PORT.rstrip() + "-bad\n"):
            with self.subTest(port=port), self.assertRaisesRegex(SystemExit, "one spc-cpp source hash"):
                self.package(port=port)

    def test_rejects_bad_package_lookup(self):
        for find in ("find_package(spc REQUIRED)", "find_package(spc 1..2 REQUIRED)", FIND + "\n" + FIND):
            with self.subTest(find=find), self.assertRaisesRegex(SystemExit, "one versioned find_package"):
                self.package(find=find)


if __name__ == "__main__":
    unittest.main()
