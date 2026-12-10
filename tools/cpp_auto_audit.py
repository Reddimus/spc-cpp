#!/usr/bin/env python3
"""Fail when C++ sources use `auto` outside the allowed cases.

Allowed: structured bindings, lambda objects, iterators, and any line with an
`auto-ok` comment. Everything else spells out its type. Without type
information, an iterator is recognized only when the whole initializer is one
iterator-producing call, such as `v.begin()`, `m.find(k)` or `std::next(it)`.
Function and template parameters are not checked. The allowlist file takes
one `relative/path.cpp|line snippet` rule per line, matched as a substring of
the stripped source line.
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

CPP_SUFFIXES = {".cpp", ".hpp", ".cc", ".cxx", ".hh", ".hxx"}
WORD_AUTO = re.compile(r"\bauto\b")
is_name = re.compile(r"[A-Za-z_]\w*").fullmatch
DECL_SPECIFIERS = {
    "const", "constexpr", "static", "volatile", "mutable",
    "constinit", "thread_local", "extern", "inline",
}
# Words that may precede `auto` without being a type-constraint (concept) name.
NOT_CONSTRAINTS = DECL_SPECIFIERS | {
    "case", "co_await", "co_return", "co_yield", "consteval", "do", "else", "explicit",
    "friend", "new", "operator", "requires", "return", "template", "throw", "typedef",
    "typename", "using", "virtual",
}
CONDITION_KEYWORDS = {"for", "if", "switch", "while"}
PAIRS = {"(": ")", "[": "]", "{": "}"}
CLOSERS = set(PAIRS.values())
# Calls that yield an iterator: container members, then functions in std.
ITERATOR_CALLS = {
    *(f".{name}" for name in "begin end cbegin cend rbegin rend crbegin crend find lower_bound"
      " upper_bound equal_range".split()),
    *(f"std::{name}" for name in "begin end cbegin cend find lower_bound upper_bound"
      " equal_range max_element min_element prev next".split()),
}
# Literals and comments come first so their contents are never read as code.
# Numbers stay whole so digit separators are not taken for character literals.
CPP_TOKEN = re.compile(
    r'(?P<skip>(?:u8|u|U|L)?R"(?P<raw>[^\s()\\]{0,16})\(.*?\)(?P=raw)"'
    r'|"(?:\\.|[^"\\\r\n])*"|\b\d[\w\'.]*|\'(?:\\.|[^\'\\\r\n])*\''
    r'|/\*.*?\*/|//[^\n]*)|[A-Za-z_]\w*|<<|[^\s]',
    re.DOTALL,
)


def partner(tokens: list[str], index: int, other: str, step: int = 1) -> int | None:
    """Index of the bracket `other` that pairs with tokens[index], searching by `step`."""
    depth = 0
    for position in range(index, len(tokens) if step > 0 else -1, step):
        depth += (tokens[position] == tokens[index]) - (tokens[position] == other)
        if depth == 0:
            return position
    return None


def statement_tokens(source: str, start: int) -> list[str]:
    """Code tokens through the `;` or unmatched closer that ends the statement.

    Literals stay: find()'s arguments show whether it is a string search.
    """
    tokens: list[str] = []
    depth = 0
    for match in CPP_TOKEN.finditer(source, start):
        if match[0].startswith(("//", "/*")):
            continue
        tokens.append(match[0])
        depth += (match[0] in PAIRS) - (match[0] in CLOSERS)
        if depth < 0 or (depth == 0 and match[0] == ";"):
            break
    return tokens


def leading_expression(tokens: list[str]) -> list[str]:
    """Tokens before the first ungrouped `,` or `;`, or an unmatched closer."""
    depth = 0
    for index, token in enumerate(tokens):
        if depth == 0 and (token in CLOSERS or token in {",", ";"}):
            return tokens[:index]
        depth += (token in PAIRS) - (token in CLOSERS)
    return tokens


def iterator_call(tokens: list[str]) -> bool:
    """Whether the whole expression is one call that yields an iterator.

    The call may end a member chain, as in `a.items().begin()`, but not be an
    operand or an argument. A type-free check cannot tell a container's find()
    from std::string's, so find() counts only with one argument and no string
    or character literal: string searches usually take a literal or a position.
    """
    while tokens[:1] == ["("] and partner(tokens, 0, ")") == len(tokens) - 1:
        tokens = tokens[1:-1]
    if not tokens or not is_name(tokens[0]):
        return False
    callee, index = tokens[0], 1
    while tokens[index:index + 2] == [":", ":"] and index + 2 < len(tokens) and is_name(tokens[index + 2]):
        callee += "::" + tokens[index + 2]
        index += 3
    call = None  # (callee, arguments) of the last call in the chain
    while index < len(tokens):
        if tokens[index] in {"(", "["}:
            end = partner(tokens, index, PAIRS[tokens[index]])
            if end is None:
                return False
            call = (callee, tokens[index + 1:end]) if tokens[index] == "(" and callee else None
            callee, index = "", end + 1
        elif tokens[index] == "." or tokens[index:index + 2] == ["-", ">"]:
            index += 1 if tokens[index] == "." else 2
            if index == len(tokens) or not is_name(tokens[index]):
                return False
            callee, call, index = "." + tokens[index], None, index + 1
        else:
            return False
    if call is None:
        return False
    callee, arguments = call
    if callee != ".find":
        return callee in ITERATOR_CALLS
    return (
        bool(arguments)
        and leading_expression(arguments) == arguments
        and not any('"' in token or token.startswith("'") for token in arguments)
    )


def placeholder_context(tokens: list[str], start: int) -> str:
    """Say whether the `auto` at tokens[start] begins a declaration statement.

    Returns "statement", "new" for a new-expression, or "other" for
    parameters, template arguments, trailing return types, and expressions.
    Only the current line is visible, so a line start counts as a statement.
    """
    index = start - 1
    # A type-constraint such as std::integral or std::convertible_to<int>.
    if index >= 1 and tokens[index] == ">" and tokens[index - 1] != "-":
        opening = partner(tokens, index, "<", -1)
        if opening and is_name(tokens[opening - 1]) and tokens[opening - 1] not in NOT_CONSTRAINTS:
            index = opening - 1
    if index >= 0 and is_name(tokens[index]) and tokens[index] not in NOT_CONSTRAINTS:
        index -= 1
        while index >= 1 and tokens[index] == tokens[index - 1] == ":":
            index -= 2
            if index < 0 or not is_name(tokens[index]):
                break
            index -= 1
    # Skip specifiers, attributes, and alignas(...).
    while index >= 0:
        if tokens[index] in DECL_SPECIFIERS:
            index -= 1
        elif tokens[index - 1:index + 1] == ["]", "]"]:
            opening = partner(tokens, index, "[", -1)
            if opening is None:
                break
            index = opening - 1
        elif tokens[index] == ")":
            opening = partner(tokens, index, "(", -1)
            if not opening or tokens[opening - 1] != "alignas":
                break
            index = opening - 2
        else:
            break
    if index < 0 or tokens[index] in {";", "{", "}", "else", "do"}:
        return "statement"
    previous = tokens[index]
    if previous == ":" and tokens[index - 1:index] != [":"]:
        return "statement"  # a label or access specifier
    if previous == "new":
        return "new"
    if previous == ")":
        opening = partner(tokens, index, "(", -1)
        if opening and tokens[opening - 1] == "new":
            return "new"  # placement new
    if previous == "(":
        keyword = index - 1 - (tokens[index - 1:index] == ["constexpr"])
        if keyword >= 0 and tokens[keyword] in CONDITION_KEYWORDS:
            return "statement"
    return "other"


def declaration_allowed(tokens: list[str]) -> bool:
    """Apply the rules to the tokens that follow a declaration's `auto`."""
    index = parentheses = 0
    while index < len(tokens) and (tokens[index] in {"*", "&", "("} or tokens[index] in DECL_SPECIFIERS):
        parentheses += tokens[index] == "("
        index += 1
    if index == len(tokens) or not is_name(tokens[index]):
        return True  # a structured binding, or an expression such as auto{x}
    index += 1
    while index < len(tokens) and tokens[index] == ")" and parentheses:
        parentheses -= 1
        index += 1
    while tokens[index:index + 2] == ["[", "["]:
        end = partner(tokens, index, "]")
        if end is None:
            return False
        index = end + 1
    following = tokens[index] if index < len(tokens) else None
    if following in {",", ")"}:
        return True  # a parameter continued from an earlier line
    if following == "=":
        initializer = tokens[index + 1:]
    elif following in {"(", "{"}:
        initializer = tokens[index + 1:partner(tokens, index, PAIRS[following])]
    else:
        return False
    lambda_allowed = lambda_initializer_allowed(initializer)
    if lambda_allowed is not None:
        return lambda_allowed
    # Every declarator of one auto declaration deduces the same type, so the
    # first initializer decides.
    return iterator_call(leading_expression(initializer))


def lambda_initializer_allowed(initializer: list[str]) -> bool | None:
    """None when the initializer is not a lambda, otherwise whether it is allowed.

    A lambda object is allowed. An invoked lambda is allowed only when its body
    is one `return` of an iterator call.
    """
    parentheses = next((i for i, token in enumerate(initializer) if token != "("), len(initializer))
    if initializer[parentheses:parentheses + 1] != ["["]:
        return None
    tokens = iter(initializer[parentheses + 1:])

    def consume_group(opener: str, contents: list[str] | None = None) -> bool:
        stack = [PAIRS.get(opener, ">")]
        for token in tokens:
            if token in PAIRS or (token == "<" and stack[-1] == ">"):
                stack.append(PAIRS.get(token, ">"))
            elif token in CLOSERS or (token == ">" and stack[-1] == ">"):
                if token != stack.pop():
                    return False
                if not stack:
                    return True
            if contents is not None:
                contents.append(token)
        return False

    if not consume_group("["):
        return False
    # Parameter lists, attributes and noexcept/decltype expressions may contain
    # braces. The closure body starts at the next ungrouped opening brace.
    first_header_token = True
    requires_expression = False
    previous = None
    for token in tokens:
        if token == "requires" and previous in {"requires", "&", "|", "!", "?", ":"}:
            requires_expression = True
        if token == "{" and not requires_expression:
            body: list[str] = []
            if not consume_group("{", body):
                return False
            invoked = False
            following = next(tokens, None)
            while (following == ")" and parentheses) or (following == "(" and not invoked):
                if following == "(":
                    if not consume_group("("):
                        return False
                    invoked = True
                else:
                    parentheses -= 1
                following = next(tokens, None)
            if parentheses or following not in {None, ";", ",", ")", "}"}:
                return False
            # Only a body that returns one iterator call, not an iterator
            # comparison or an incidental call, yields an iterator.
            return not invoked or (
                len(body) > 2 and body[0] == "return" and body[-1] == ";" and iterator_call(body[1:-1])
            )
        if token in PAIRS or (first_header_token and token == "<"):
            if not consume_group(token):
                return False
            if token == "{":
                requires_expression = False  # that brace held a requires-expression
        elif token in CLOSERS or token == ";":
            return False
        first_header_token = False
        previous = token
    return False


def line_allowed(code_line: str, source: str, line_offset: int) -> bool:
    """Check every `auto` on a line whose literals and comments are blanked."""
    matches = list(CPP_TOKEN.finditer(code_line))
    tokens = [match[0] for match in matches]
    for index, token in enumerate(tokens):
        if token != "auto":
            continue
        start = end = index
        if tokens[index - 2:index] == ["decltype", "("] and tokens[index + 1:index + 2] == [")"]:
            start, end = index - 2, index + 1
        context = placeholder_context(tokens, start)
        if context == "new" or (context == "statement" and not declaration_allowed(
            statement_tokens(source, line_offset + matches[end].end())
        )):
            return False
    return True


def cpp_files(repo_root: Path) -> list[str]:
    # Include untracked, non-ignored files so a new test file is audited
    # locally before CI sees it.
    listed = subprocess.run(
        ["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"],
        cwd=repo_root, check=True, capture_output=True, text=True,
    ).stdout
    files: list[str] = []
    for name in sorted(set(listed.split("\0")) - {""}):
        path = Path(name)
        in_build = any(part in {"build", "_deps"} or part.startswith("build-") for part in path.parts[:-1])
        if path.suffix in CPP_SUFFIXES and not in_build and (repo_root / path).exists():
            files.append(path.as_posix())  # exists() skips a deletion not yet staged
    return files


def collect_violations(repo_root: Path, rules: list[tuple[str, str]]) -> list[tuple[str, int, str]]:
    violations: list[tuple[str, int, str]] = []
    for relative_path in cpp_files(repo_root):
        source = (repo_root / relative_path).read_text()
        opt_out_lines: set[int] = set()

        def blank(match: re.Match[str]) -> str:
            """Blank a literal or comment without moving code, noting `auto-ok` comment lines."""
            if match.lastgroup != "skip":
                return match[0]
            if match[0].startswith(("//", "/*")):
                first = source.count("\n", 0, match.start()) + 1
                parts = enumerate(match[0].split("\n"), start=first)
                opt_out_lines.update(number for number, part in parts if "auto-ok" in part)
            return re.sub(r"[^\n\r]", " ", match[0])

        code = CPP_TOKEN.sub(blank, source)
        line_offset = 0
        for line_number, (line, code_line) in enumerate(zip(source.split("\n"), code.split("\n")), 1):
            if (
                WORD_AUTO.search(code_line)
                and line_number not in opt_out_lines
                and not line_allowed(code_line, source, line_offset)
                and not any(path == relative_path and snippet in line.strip() for path, snippet in rules)
            ):
                violations.append((relative_path, line_number, line.strip()))
            line_offset += len(line) + 1
    return violations


def read_allowlist(path: Path) -> list[tuple[str, str]]:
    rules: list[tuple[str, str]] = []
    for raw in path.read_text().splitlines() if path.exists() else []:
        stripped = raw.strip()
        if stripped and not stripped.startswith("#"):
            relative_path, bar, snippet = stripped.partition("|")
            if not bar:
                raise ValueError(f"invalid allowlist rule: {raw!r}")
            rules.append((relative_path.strip(), snippet.strip()))
    return rules


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--repo-root", default=".")
    parser.add_argument("--allowlist", default="tools/cpp_auto_allowlist.txt")
    parser.add_argument("--write-allowlist", action="store_true")
    args = parser.parse_args()
    repo_root = Path(args.repo_root).resolve()
    allowlist = repo_root / args.allowlist
    violations = collect_violations(repo_root, [] if args.write_allowlist else read_allowlist(allowlist))
    if args.write_allowlist:
        allowlist.parent.mkdir(parents=True, exist_ok=True)
        header = ["# Exceptions to the explicit-type rule, one per line:", "# relative/path.cpp|line snippet"]
        allowlist.write_text("\n".join(header + [f"{path}|{line}" for path, _, line in violations]) + "\n")
        return 0
    if not violations:
        print("cpp_auto_audit: no disallowed local auto usage found")
        return 0
    print("cpp_auto_audit: disallowed local auto usage found", file=sys.stderr)
    for path, line_number, line in violations:
        print(f"{path}:{line_number}: {line}", file=sys.stderr)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
