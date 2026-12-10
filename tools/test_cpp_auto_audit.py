"""Exercise the explicit-type audit through its command-line interface."""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).with_name("cpp_auto_audit.py")

# Each source is one file, flagged on its first line and nowhere else.
REJECTED = [
    # Scalars, including mid-line, conditional, and placeholder-type declarations.
    "auto value = values[0];",
    "if (auto value = compute(); value) {}",
    "switch (auto value = compute(); value) {}",
    "} else if (auto value = compute(); value) {}",
    "while (auto value = compute()) {}",
    "if constexpr (auto value = compute(); value) {}",
    "decltype(auto) value = compute();",
    "static decltype(auto) value = compute();",
    "std::integral auto value = 42;",
    "const std::convertible_to<std::vector<int>> auto value = 42;",
    "int a = 1; auto b = 2;",
    "int f() { auto x = g(); return x; }",
    "struct S { static constexpr auto value = 42; };",
    "auto fn = [] { auto x = 1; return x; };",
    "auto it = values.begin(); auto n = 5;",
    "for (int i = 0; auto& value : values) {}",
    "int* p = new auto(42);",
    "int* p = new const auto{42};",
    "int* p = new (buffer) auto(42);",
    # Immediately invoked lambdas.
    "auto value = []{ return 42; }();",
    "auto value = [] static { return 42; }();",
    "auto value = ([] { return 42; })();",
    "auto value = (([] { return 42; }))();",
    "auto value = ([&] { return values.begin() != values.end(); })();",
    "auto value = (([&] { return values.begin() != values.end(); })());",
    "auto value = [] { int pair[2]{1, 2}; auto [a, b] = pair; return a + b; }();",
    "auto value = [] { return values.begin() != values.end(); }();",
    "auto value = [] { return values.begin(); }() == values.end();",
    "auto value = [] { return std::distance(values.begin(), values.end()); }();",
    "auto value = [](int n) constexpr noexcept -> int { return n; }(42);",
    "auto value = [n = values[0]] { return n; } /* call */ ();",
    "auto value = []\n{\n    if (true) { return 42; }\n    return 0;\n}\n();",
    'auto value = [] { const char* text = "}();"; return 42; }();',
    'auto value = [] { const char* text = R"tag(}\n(); ")tag"; return 42; }();',
    "auto value = [] { /* } */ // }\n    return 42;\n}();",
    "auto value = [] { return [] { return 42; }(); }();",
    # An iterator call that is only part of the initializer.
    "auto pos = text.find(',');",
    'auto pos = text.find("ab");',
    "auto pos = text.find(separator, 2);",
    "auto pos = [&] { return text.find(','); }();",
    "auto size = std::distance(v.begin(), v.end());",
    "auto found = table.find(key) != table.end();",
    "auto first = *values.begin();",
    "auto value = lookup(values.begin());",
    "auto next = values.begin() + 1;",
    "auto value = values.begin()->second;",
    "auto value = std::ranges::find(values, 42);",
    "auto it(values.size());",
    "auto value = values.begin()();",
    "auto value =\n    lookup(values.begin());",
    # Exemptions inside literals and comments.
    'auto value = std::string("values.begin(");',
    'auto value = std::string("auto-ok");',
    'auto value = std::string("auto [a, b] = pair;");',
    'auto value = std::string("[] { return 42; }");',
    "auto value = 42; // values.begin(",
    "auto /* declaration */ value = 42;",
    "/* auto [a, b] = pair; */ auto value = 42;",
    "auto value = 42; // [] { return 42; }",
    "auto value = [] {\n    // auto-ok: an inner line only\n    return 42;\n}();",
    "auto value = 42; /* auto [a, b] = pair; */",
    'auto value = [] { const char* text = "auto-ok"; return 42; }();',
    'auto value = [] { const char* text = "auto [a, b] = pair;"; return 42; }();',
    'auto value = [] { const char* text = R"tag(// auto-ok)tag"; return 42; }();',
    "auto value = [] { /* auto [a, b] = pair; */ return 42; }();",
    # Scalar references, pointers, specifiers, and attributes.
    "auto&& value = 42;",
    "auto** value = pointers;",
    "auto*** value = &pointers;",
    "const auto&& value = 42;",
    "[[maybe_unused]] auto value = 42;",
    "alignas(8) auto value = 42;",
    "alignas(alignof(int)) auto value = 42;",
    "alignas(alignof(int) == 4 ? 8 : 16) auto value = [] { return 42; }();",
    "auto ((value)) = 42;",
    "auto (value) = [] { return 42; }();",
    "thread_local auto value = 42;",
    "static constinit auto value = 42;",
    "extern auto value = 42;",
    "auto extern value = 42;",
    "inline auto value = 42;",
    "auto*& value = pointer;",
    "auto* const* value = pointers;",
    "auto const* const* value = pointers;",
    "auto volatile* value = pointer;",
    "auto&& value = [] { return 42; }();",
    "auto** value = [] { return pointers; }();",
]

# Each source is one file with no findings.
ALLOWED = [
    # Lambda objects.
    "auto fn = [](int n) { return n; };",
    'auto fn = [x = values[0], text = "]"]() { return x; };',
    "auto fn = [n = 1'000, text = R\"tag(\" ] \")tag\"]() constexpr { return n; };",
    "auto stateless = [] static { return 1; };",
    "auto fn = [] static { return 42; };",
    "auto fn = ([] { return 42; });",
    "auto fn = (([] { return 42; }));",
    "auto fn = [] { int pair[2]{1, 2}; auto [a, b] = pair; return a + b; };",
    "auto fn = []() mutable noexcept { return 42; };",
    "auto fn = []() consteval -> int { return 42; };",
    "auto fn = []<typename T>(T n) constexpr noexcept -> T { return n; };",
    "auto fn = []<int N = 1 << 2>() { return N; };",
    "auto fn = []<typename T>(T n) requires true && requires { n + n; } { return n; };",
    "auto fn = []<typename T> requires true (T n) requires true { return n; };",
    "auto fn = []<typename T = decltype([] { return 42; })>() { return T{}; };",
    "auto fn = []<typename T>(T n) requires requires { n + n; } { return n; };",
    "auto fn = []\n{\n    if (true) { return 42; }\n    return 0;\n};",
    'auto fn = [text = R"tag(]\n" [)tag"]() { return text; };',
    'auto fn = [] { const char* text = "}();"; return text; };',
    'auto fn = [] { const char* text = R"tag(}\n(); ")tag"; return text; };',
    "auto fn = [] { /* } */ // }\n    return 1'000;\n};",
    "auto fn = [] { return [] { return 42; }(); };",
    "auto f = [](int x) { return x; };",
    "auto f = [](auto x, const auto& y) { return x + y; };",
    "auto f = [](std::integral auto x) { return x; };",
    "auto f = []() -> decltype(auto) { return 42; };",
    "auto f = []() -> const auto& { return value; };",
    # Invoked lambdas that return an iterator call directly.
    *(
        wrapper.format(expression)
        for expression in ["values.begin()", "(values.begin())", "std::begin(values)", "std::next(values.begin())"]
        for wrapper in [
            "auto it = [&] {{ return {}; }}();",
            "auto it = ([&] {{ return {}; }})();",
            "auto it = ([&] {{ return {}; }}());",
            "auto it = (([&] {{ return {}; }})());",
        ]
    ),
    # Whole iterator initializers.
    "auto it = m.find(k);",
    "auto it = m.find(make_key(a, b));",
    "auto it = (m.find(k));",
    "auto it{values.begin()};",
    "auto it(values.cend());",
    "auto it = config.layers().find(id);",
    "auto it = this->items_.lower_bound(key);",
    "auto range = table.equal_range(key);",
    "auto it = std::find(values.begin(), values.end(), 42);",
    "auto it = std::next(values.begin(), 2);",
    "auto it = std::max_element(values.begin(), values.end());",
    "auto a = values.begin(), b = values.end();",
    "for (auto it = values.begin(); it != values.end(); ++it) {}",
    "if (auto it = m.find(k); it != m.end()) {}",
    "auto it = m.find(k); auto other = m.find(j);",
    "auto it =\n    m.upper_bound(k);",
    # Structured bindings and parameters.
    "for (auto& [k, v] : m) {}",
    "const auto& [a, b] = pair;",
    "int f() { auto [a, b] = pair; return a; }",
    "int pair[2]{1, 2};\nauto [a, b] = pair;",
    "int pair[2]{1, 2};\nconst auto& [a, b] = pair;",
    "int pair[2]{1, 2};\nif (auto [a, b] = pair; a) {}",
    "void g(std::integral auto value, auto&& other);",
    "template <auto N> int h();",
    "template <typename T, std::integral auto N> int h();",
    "auto fn = [](\n    auto&& end) { return end; };",
    "auto fn = [](\n    auto const& end,\n    auto&& other) { return end; };",
    "auto fn = [](\n    auto&& end [[maybe_unused]]) { return end; };",
    # Lambdas and iterators behind references, pointers, specifiers, and attributes.
    "auto&& fn = [] { return 42; };",
    "auto const& fn = [] { return 42; };",
    "[[maybe_unused]] auto&& fn = [] { return 42; };",
    "alignas(8) auto fn = [] { return 42; };",
    "alignas(alignof(int) == 4 ? 8 : 16) auto fn = [] { return 42; };",
    "static constinit auto fn = [] { return 42; };",
    "thread_local auto fn = [] { return 42; };",
    "auto constinit static fn = [] { return 42; };",
    "auto extern fn = [] { return 42; };",
    "auto inline fn = [] { return 42; };",
    "extern auto fn = [] { return 42; };",
    "inline auto fn = [] { return 42; };",
    "auto&& [a, b] = pair;",
    "auto const& [a, b] = pair;",
    "auto&& it = values.begin();",
    "auto* it = std::begin(pair);",
    "auto* const it = std::begin(pair);",
    "auto** it = std::begin(pointer_array);",
    "auto* volatile it = std::begin(pair);",
    "auto&& it = table.find(0);",
    "auto static it = table.find(0);",
    "auto thread_local it = table.find(0);",
    "auto const& it = table.find(0);",
    "auto (it) = table.find(0);",
    "auto ((it)) = table.find(0);",
    # Comment opt-outs, and `auto` inside literals and comments.
    "auto value = 42; // auto-ok: generated contract",
    "/* auto-ok: generated contract */ auto value = 42;",
    "auto value = 42; /* auto-ok: generated contract */",
    "auto value = 42; /* auto-ok: generated\ncontract */",
    "auto value = [] { return 42; }(); // auto-ok: scalar result",
    'const char* text = R"tag(\nauto ignored = 42;\n\vauto ignored = 42;\f)tag";\n/*\nauto ignored = 42;\n*/\n'
    "auto fn = /* capture follows */ [] { return 42; };\nauto it = values.begin();",
    "const char* text = \"\\\nauto ignored = 42;\";\nchar letter = '\\\nX';\nauto fn = [] { return 42; };",
]

# Files flagged elsewhere than line 1: (source, flagged line numbers).
FLAGGED_LATER = [
    # The CRLF and non-ASCII text before the declarations must not shift line numbers.
    (
        'const char* label = "café";\r\nauto fn =\r\n    [] static { return 42; };\r\n'
        "auto value =\r\n    [] static { return 42; }();\r\nauto it =\r\n    [&] { return values.begin(); }();",
        [4],
    ),
    # A stray quote in skipped preprocessor text must not hide what follows.
    *(
        (f"#if 0\n{message}\n#endif\nauto value = 42;\nchar marker = 'x';\nconst char* text = \"ok\";", [4])
        for message in ["this isn't code", '"unfinished message', "#error compiler's diagnostic"]
    ),
]

CASES = [(source, [1]) for source in REJECTED] + [(source, []) for source in ALLOWED] + FLAGGED_LATER


class AutoAuditTests(unittest.TestCase):
    def setUp(self):
        # A parent directory named like a build tree must not hide sources.
        temp = tempfile.TemporaryDirectory(prefix="builder-audit-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "repo"
        self.root.mkdir()
        self.git("init", "-q")

    def git(self, *args):
        subprocess.run(["git", "-C", str(self.root), *args], check=True)

    def write(self, files):
        for name, source in files.items():
            (self.root / name).parent.mkdir(parents=True, exist_ok=True)
            (self.root / name).write_bytes(source.encode() + b"\n")

    def audit(self, *args):
        return subprocess.run(
            [sys.executable, str(SCRIPT), "--repo-root", str(self.root), *args],
            capture_output=True, text=True, check=False,
        )

    def test_cases(self):
        self.write({f"case{index:03d}.cpp": source for index, (source, _) in enumerate(CASES)})
        result = self.audit()
        self.assertEqual(result.returncode, 1)
        findings = {}
        for finding in result.stderr.splitlines()[1:]:
            location, text = finding.split(": ", 1)
            name, line = location.split(":")
            findings.setdefault(name, []).append((int(line), text))
        for index, (source, lines) in enumerate(CASES):
            with self.subTest(source=source):
                expected = [(line, source.splitlines()[line - 1].strip()) for line in lines]
                self.assertEqual(findings.get(f"case{index:03d}.cpp", []), expected)

    def test_file_selection(self):
        self.git("config", "core.quotePath", "true")
        scalar = "auto value = 42;"
        self.write({"deleted.cpp": scalar})
        self.git("add", ".")
        (self.root / "deleted.cpp").unlink()
        audited = ["lambda café.cpp", "src/buildsys/builder.cpp"]
        skipped = ["build/a.cpp", "build-asan/a.cpp", "src/_deps/a.cpp", "notes.txt"]
        self.write({name: scalar for name in audited + skipped})
        self.assertEqual(
            self.audit().stderr,
            "cpp_auto_audit: disallowed local auto usage found\n"
            + "".join(f"{name}:1: {scalar}\n" for name in audited),
        )

    def test_allowlist_regeneration_is_idempotent(self):
        self.write({"value.cpp": "auto value = 42;"})
        allowlist = self.root / "tools/cpp_auto_allowlist.txt"
        self.assertEqual(self.audit("--write-allowlist").returncode, 0)
        first = allowlist.read_text()
        self.assertIn("value.cpp|auto value = 42;", first)
        self.assertEqual(self.audit("--write-allowlist").returncode, 0)
        self.assertEqual(allowlist.read_text(), first)
        result = self.audit()
        self.assertEqual((result.returncode, result.stdout), (0, "cpp_auto_audit: no disallowed local auto usage found\n"))


if __name__ == "__main__":
    unittest.main()
