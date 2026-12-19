#!/usr/bin/env python3
"""Generate the STB-style single-header distribution of kb.

The modular source tree (include/kb/ + arch/x86_64/ + arch/aarch64/) remains
the source of truth. This tool concatenates the public headers, private
headers, C sources and architecture assembly sources into one file guarded by
KB_IMPLEMENTATION. x86_64 and AArch64 implementations live in the same header
and are selected with the compiler's own architecture predefined macros
(__x86_64__ / __aarch64__).

Assembly sources are embedded as file-scope GNU C asm. The x86_64 entry.S
contains one C-preprocessor debug macro; it is converted into a C
preprocessor conditional around asm strings so KB_CONFIG_DEBUG still works in
the generated header.
"""

from __future__ import annotations

import argparse
import re
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Optional

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_OUTPUT = ROOT / "build" / "single-header" / "kb.h"

OUTER_GUARD = "KB_SINGLE_HEADER_H"
EXTERNAL_INCLUDES = {"ktypes.h"}

PUBLIC_HEADERS = [
    ROOT / "include/kb/config.h",
    ROOT / "include/kb/kb.h",
    ROOT / "include/kb/debug.h",
    ROOT / "include/kb/x86_64.h",
    ROOT / "include/kb/aarch64.h",
    ROOT / "include/kb/riscv64.h",
]

COMMON_INTERNAL_HEADERS = [
    ROOT / "platform/common/platform.h",
    ROOT / "platform/common/console.h",
]
PLATFORM_SOURCES = [
    ROOT / "platform/qemu-q35-x86_64/platform.c",
    ROOT / "platform/qemu-virt-aarch64/platform.c",
    ROOT / "platform/qemu-virt-riscv64/platform.c",
]


@dataclass(frozen=True)
class ArchSources:
    name: str
    condition: str
    internal_headers: list[Path]
    c_sources: list[Path]
    asm_sources: list[Path]
    require_debug_block: bool
    asm_tail: str = ""


ARCHES = [
    ArchSources(
        name="x86_64",
        condition="defined(__x86_64__)",
        internal_headers=[
            ROOT / "arch/x86_64/io.h",
            ROOT / "arch/x86_64/multiboot.h",
            ROOT / "arch/x86_64/internal.h",
        ],
        c_sources=[
            ROOT / "arch/x86_64/debug.c",
            ROOT / "arch/x86_64/boot.c",
            ROOT / "arch/x86_64/ap.c",
            ROOT / "arch/x86_64/power.c",
        ],
        asm_sources=[
            ROOT / "arch/x86_64/entry.S",
            ROOT / "arch/x86_64/ap_trampoline.S",
        ],
        require_debug_block=True,
        asm_tail=".section .text\n.code64",
    ),
    ArchSources(
        name="aarch64",
        condition="defined(__aarch64__)",
        internal_headers=[
            ROOT / "arch/aarch64/internal.h",
        ],
        c_sources=[
            ROOT / "arch/aarch64/debug.c",
            ROOT / "arch/aarch64/boot.c",
            ROOT / "arch/aarch64/mmu.c",
            ROOT / "arch/aarch64/psci.c",
            ROOT / "arch/aarch64/ap.c",
            ROOT / "arch/aarch64/power.c",
        ],
        asm_sources=[
            ROOT / "arch/aarch64/entry.S",
            ROOT / "arch/aarch64/vectors.S",
        ],
        require_debug_block=False,
        asm_tail=".section .text",
    ),
    ArchSources(
        name="riscv64",
        condition="defined(__riscv) && __riscv_xlen == 64",
        internal_headers=[
            ROOT / "arch/riscv64/internal.h",
        ],
        c_sources=[
            ROOT / "arch/riscv64/debug.c",
            ROOT / "arch/riscv64/boot.c",
            ROOT / "arch/riscv64/mmu.c",
            ROOT / "arch/riscv64/sbi.c",
            ROOT / "arch/riscv64/ap.c",
            ROOT / "arch/riscv64/power.c",
        ],
        asm_sources=[
            ROOT / "arch/riscv64/entry.S",
            ROOT / "arch/riscv64/trap.S",
        ],
        require_debug_block=False,
        asm_tail=".section .text",
    ),
]

INTERNAL_HEADERS = COMMON_INTERNAL_HEADERS + [
    p for arch in ARCHES for p in arch.internal_headers
]
ALL_SOURCES = [p for arch in ARCHES for p in arch.c_sources + arch.asm_sources]

INCLUDE_RE = re.compile(r'^\s*#\s*include\s+([<"])([^>"]+)[>"]')
ANY_INCLUDE_RE = re.compile(r"^\s*#\s*include\b")
DEBUG_BEGIN = "/* @kb-single-header-debug-begin */"
DEBUG_END = "/* @kb-single-header-debug-end */"


class AmalgamateError(Exception):
    pass


def rel(path: Path) -> str:
    return path.relative_to(ROOT).as_posix()


def read_text(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def package_version() -> str:
    text = read_text(ROOT / "kpackage.toml")
    match = re.search(r'^\s*version\s*=\s*"([^"]+)"', text, re.M)
    if match is None:
        raise AmalgamateError("kpackage.toml has no package version")
    return match.group(1)


def check_file_sets() -> None:
    checks = [
        (
            "public header",
            set((ROOT / "include/kb").glob("*.h")),
            set(PUBLIC_HEADERS),
        )
    ]
    checks.extend(
        [
            (
                "platform header",
                set((ROOT / "platform").glob("**/*.h")),
                set(COMMON_INTERNAL_HEADERS),
            ),
            (
                "platform source",
                set((ROOT / "platform").glob("**/*.c")),
                set(PLATFORM_SOURCES),
            ),
        ]
    )
    for arch in ARCHES:
        directory = ROOT / "arch" / arch.name
        checks.extend(
            [
                (
                    f"{arch.name} header",
                    set(directory.glob("*.h")),
                    set(arch.internal_headers),
                ),
                (
                    f"{arch.name} C source",
                    set(directory.glob("*.c")),
                    set(arch.c_sources),
                ),
                (
                    f"{arch.name} assembly source",
                    set(directory.glob("*.S")),
                    set(arch.asm_sources),
                ),
            ]
        )

    for label, found, expected in checks:
        missing = expected - found
        extra = found - expected
        if missing:
            raise AmalgamateError(
                f"missing {label}(s): {', '.join(sorted(rel(p) for p in missing))}"
            )
        if extra:
            raise AmalgamateError(
                f"unregistered {label}(s): {', '.join(sorted(rel(p) for p in extra))}; "
                "update tools/amalgamate.py"
            )


def resolve_include(current: Path, target: str, delimiter: str) -> Optional[Path]:
    if target in EXTERNAL_INCLUDES:
        if delimiter != '"':
            raise AmalgamateError(
                f"{rel(current)}: external dependency must use quotes: {target!r}"
            )
        return None
    if delimiter != '"':
        raise AmalgamateError(
            f"{rel(current)}: non-local include <{target}> is not allowed"
        )
    if target.startswith("kb/"):
        candidate = (ROOT / "include" / target).resolve()
    else:
        candidate = (current.parent / target).resolve()
    header_set = {p.resolve() for p in PUBLIC_HEADERS + INTERNAL_HEADERS}
    if candidate not in header_set:
        raise AmalgamateError(
            f"{rel(current)}: include {target!r} is not part of kb's modular headers"
        )
    return candidate


def strip_includes(path: Path, kind: str) -> str:
    """Remove module includes and reject unknown active includes.

    kind is one of public, internal, source, assembly. Public headers may only
    depend on other public headers; private headers and sources may use both
    public and private headers.
    """
    text = read_text(path)
    out: list[str] = []
    public_set = {p.resolve() for p in PUBLIC_HEADERS}
    for line_no, line in enumerate(text.splitlines(), 1):
        match = INCLUDE_RE.match(line)
        if match:
            target = match.group(2)
            delimiter = match.group(1)
            dependency = resolve_include(path, target, delimiter)
            if dependency is None:
                continue
            if kind == "public" and dependency not in public_set:
                raise AmalgamateError(
                    f"{rel(path)}:{line_no}: public header may not include private header "
                    f"{target!r}"
                )
            if kind == "assembly" and dependency not in public_set:
                # Assembly may include the public config header for its
                # preprocessor block; no private C headers are needed.
                raise AmalgamateError(
                    f"{rel(path)}:{line_no}: assembly may not include private header "
                    f"{target!r}"
                )
            continue
        if ANY_INCLUDE_RE.match(line):
            raise AmalgamateError(f"{rel(path)}:{line_no}: unsupported include form")
        out.append(line)
    return "\n".join(out).rstrip() + "\n"


def section(title: str, path: Path) -> str:
    return (
        "\n"
        "/* ============================================================================\n"
        f" * {title}: {rel(path)}\n"
        " * ========================================================================== */\n"
    )


def strip_asm_comments(text: str) -> str:
    return re.sub(r"/\*.*?\*/", "", text, flags=re.S)


def split_debug_block(
    lines: list[str], path: Path
) -> tuple[list[str], list[str], list[str]]:
    """Return (true branch, false branch, remaining lines).

    The source may use explicit comments around exactly one #if KB_CONFIG_DEBUG
    block. The block is converted into a C-preprocessor conditional around
    asm strings by the caller.
    """
    begin = None
    end = None
    for index, line in enumerate(lines):
        stripped = line.strip()
        if stripped == DEBUG_BEGIN:
            if begin is not None:
                raise AmalgamateError(f"{rel(path)}: duplicate debug block begin")
            begin = index
        elif stripped == DEBUG_END:
            if end is not None:
                raise AmalgamateError(f"{rel(path)}: duplicate debug block end")
            end = index
    if begin is None and end is None:
        return [], [], lines
    if begin is None or end is None or end <= begin:
        raise AmalgamateError(f"{rel(path)}: incomplete debug block markers")

    block = lines[begin + 1:end]
    outside = lines[:begin] + lines[end + 1:]

    # The block is the C-preprocessor debug macro in entry.S. Remove block
    # comments and blank lines before parsing the two branches.
    text = strip_asm_comments("\n".join(block))
    block_lines = [line.strip() for line in text.splitlines() if line.strip()]
    if not block_lines or block_lines[0] != "#if KB_CONFIG_DEBUG":
        raise AmalgamateError(f"{rel(path)}: debug block must start with #if KB_CONFIG_DEBUG")
    if block_lines[-1] != "#endif":
        raise AmalgamateError(f"{rel(path)}: debug block must end with #endif")
    inner = block_lines[1:-1]
    if inner.count("#else") != 1:
        raise AmalgamateError(f"{rel(path)}: debug block must contain one #else")
    else_at = inner.index("#else")
    true_lines = inner[:else_at]
    false_lines = inner[else_at + 1:]
    for branch_name, branch in (("true", true_lines), ("false", false_lines)):
        for line in branch:
            if line.startswith("#"):
                raise AmalgamateError(
                    f"{rel(path)}: unsupported preprocessor directive in debug {branch_name} branch: {line}"
                )
    return true_lines, false_lines, outside


def process_assembly(
    paths: list[Path], require_debug_block: bool
) -> tuple[Optional[list[str]], Optional[list[str]], list[str]]:
    true_branch: Optional[list[str]] = None
    false_branch: Optional[list[str]] = None
    main_lines: list[str] = []

    for path in paths:
        text = strip_includes(path, "assembly")
        lines = text.splitlines()
        true_now, false_now, outside = split_debug_block(lines, path)
        if true_now or false_now:
            if true_branch is not None:
                raise AmalgamateError(f"{rel(path)}: multiple debug blocks")
            true_branch, false_branch = true_now, false_now

        # Strip comments and section metadata that should not appear in the
        # generated header. Reject any remaining C-preprocessor directives.
        text = strip_asm_comments("\n".join(outside))
        for line_no, line in enumerate(text.splitlines(), 1):
            stripped = line.strip()
            if not stripped:
                continue
            if stripped.startswith("#"):
                raise AmalgamateError(
                    f"{rel(path)}:{line_no}: unexpected preprocessor directive in assembly: {stripped}"
                )
            if stripped.startswith(".section .note.GNU-stack"):
                continue
            main_lines.append(stripped)

    if require_debug_block and (true_branch is None or false_branch is None):
        raise AmalgamateError("assembly debug block not found")
    return true_branch, false_branch, main_lines


def c_string(line: str) -> str:
    escaped = line.replace("\\", "\\\\").replace('"', '\\"')
    return f'    "{escaped}\\n"'


def assembly_block(arch: ArchSources) -> str:
    true_branch, false_branch, main_lines = process_assembly(
        arch.asm_sources, arch.require_debug_block
    )
    out: list[str] = []
    out.append("\n")
    out.append("/* ============================================================================\n")
    out.append(
        f" * {arch.name} startup inline assembly "
        f"(generated from {', '.join(rel(p) for p in arch.asm_sources)})\n"
    )
    out.append(" * ========================================================================== */\n")
    out.append("__asm__(\n")
    if true_branch is not None and false_branch is not None:
        out.append("#if KB_CONFIG_DEBUG\n")
        out.extend(c_string(line) for line in true_branch)
        out.append("#else\n")
        out.extend(c_string(line) for line in false_branch)
        out.append("#endif\n")
    out.extend(c_string(line) for line in main_lines)
    if arch.asm_tail:
        for line in arch.asm_tail.splitlines():
            out.append(c_string(line))
    out.append(");\n")
    return "\n".join(out)


def preamble() -> str:
    version = package_version()
    license_text = read_text(ROOT / "LICENSE").rstrip()
    lines = [
        "/*",
        f" * kb single-header distribution, version {version}",
        " *",
        " * Generated by tools/amalgamate.py from include/kb/, platform/ and",
        " * arch/x86_64/ + arch/aarch64/. Do not edit this file directly; edit",
        " * the modular sources and run `make single-header`.",
        " *",
        " * STB-style usage:",
        " *   In exactly one C translation unit:",
        ' *     #define KB_IMPLEMENTATION',
        ' *     #include "kb.h"',
        " *   In every other translation unit:",
        ' *     #include "kb.h"',
        " *",
        " * The implementation is selected by the compiler architecture predefined",
        " * macros: __x86_64__ uses the x86_64/Multiboot1 backend, __aarch64__ uses",
        " * the AArch64 backend, __riscv (RV64) uses the RISC-V 64/SBI backend.",
        " * Platform profiles live in platform/ and are selected by KB_CONFIG_PLATFORM.",
        " *",
        " * This header depends on ktypes.h for its base types.",
        " * The payload's linker script must place the boot entry at the image start",
        " * and include kb_boot.ld (x86_64) or kb_boot_aarch64.ld (AArch64).",
        " *",
        " * License:",
        " *",
    ]
    for license_line in license_text.splitlines():
        if license_line:
            lines.append(" * " + license_line.replace("*/", "* /"))
        else:
            lines.append(" *")
    lines.extend([
        " */",
        f"#ifndef {OUTER_GUARD}",
        f"#define {OUTER_GUARD}",
        "",
        '#include "ktypes.h"',
    ])
    return "\n".join(lines) + "\n"


def generate() -> tuple[str, int, int, int]:
    check_file_sets()
    parts: list[str] = [preamble()]
    for path in PUBLIC_HEADERS:
        parts.append(section("public declarations", path))
        parts.append(strip_includes(path, "public"))

    parts.append("\n#ifdef KB_IMPLEMENTATION\n")
    parts.append("/* Implementation section: only compiled in one translation unit. */\n")
    for path in COMMON_INTERNAL_HEADERS:
        parts.append(section("platform helper", path))
        parts.append(strip_includes(path, "internal"))
    for arch in ARCHES:
        parts.append(f"\n#if {arch.condition}\n")
        parts.append(assembly_block(arch))
        for path in arch.internal_headers:
            parts.append(section("implementation helper", path))
            parts.append(strip_includes(path, "internal"))
        for path in arch.c_sources:
            parts.append(section("implementation source", path))
            parts.append(strip_includes(path, "source"))
        parts.append(f"\n#endif /* {arch.name} */\n")
    for path in PLATFORM_SOURCES:
        parts.append(section("platform profile", path))
        parts.append(strip_includes(path, "source"))
    parts.append(
        "\n#if !defined(__x86_64__) && !defined(__aarch64__) && \\\n"
        "    !(defined(__riscv) && __riscv_xlen == 64)\n"
        "#error \"kb: unsupported target architecture\"\n"
        "#endif\n"
    )
    parts.append("\n#endif /* KB_IMPLEMENTATION */\n")
    parts.append(f"#endif /* {OUTER_GUARD} */\n")

    text = "\n".join(parts)
    for line in text.splitlines():
        if not ANY_INCLUDE_RE.match(line):
            continue
        match = INCLUDE_RE.match(line)
        if (
            match is None
            or match.group(1) != '"'
            or match.group(2) not in EXTERNAL_INCLUDES
        ):
            raise AmalgamateError(
                "generated header still contains an unexpected active #include"
            )
    source_count = len(ALL_SOURCES)
    return text, len(PUBLIC_HEADERS), len(INTERNAL_HEADERS), source_count


def main(argv: Optional[list[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--output",
        type=Path,
        default=DEFAULT_OUTPUT,
        help=f"output path (default: {DEFAULT_OUTPUT.relative_to(ROOT)})",
    )
    args = parser.parse_args(argv)
    try:
        text, public_count, internal_count, source_count = generate()
        output = args.output
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(text, encoding="utf-8")
    except (AmalgamateError, OSError) as error:
        print(f"single header: FAILED: {error}", file=sys.stderr)
        return 1

    try:
        shown = output.resolve().relative_to(ROOT)
    except ValueError:
        shown = output
    print(
        f"single header: OK ({public_count} public headers, "
        f"{internal_count} private headers, {source_count} sources -> {shown})"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
