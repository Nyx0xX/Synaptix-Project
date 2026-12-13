#!/usr/bin/env python3
"""Static include checker for the Synaptix client source tree (run with `python -B`)."""

import argparse
import fnmatch
import re
import sys
from pathlib import Path

ALLOWED_DEPS = {
    "core": {"core"},
    "assets": {"assets", "core"},
    "data": {"data", "core"},
    "net": {"net", "core"},
    "audio": {"audio", "core"},
    "world": {"world", "core", "assets", "data", "net"},
    "render": {"render", "core", "assets"},
    "ui": {"ui", "core", "data", "world", "render"},
    "app": {"app", "core", "assets", "data", "net", "world", "render", "ui", "audio"},
}
MODULES = set(ALLOWED_DEPS)
VENDORED_PREFIXES = {"renderer": {"render"}, "protocol": {"net"}}
DIRECT3D_PATTERNS = ["d3d11*.h", "dxgi*.h", "d3dcompiler.h", "d3d10*.h", "d2d1*.h", "dwrite*.h"]
D3D9_PATTERNS = ["d3d9*.h", "d3dx9*.h", "d3d8*.h"]
PLATFORM_HEADERS = {
    "windows.h", "winsock2.h", "ws2tcpip.h", "mmsystem.h", "shellapi.h", "xaudio2.h", "mmdeviceapi.h", "audioclient.h",
}
PLATFORM_MODULES = {"app", "core", "net", "render", "audio"}
EXTENSIONS = {".h", ".hpp", ".inl", ".cpp"}

INCLUDE_RE = re.compile(r'^\s*#\s*include\s*(?:"([^"]+)"|<([^>]+)>)')


def matches_any(name, patterns):
    return any(fnmatch.fnmatchcase(name, pattern) for pattern in patterns)


def check(root):
    src = root / "src"
    violations = []
    file_count = 0
    include_count = 0

    def report(path, line, rule, message):
        violations.append("%s:%d: [%s] %s" % (path, line, rule, message))

    for path in sorted(p for p in src.rglob("*") if p.is_file() and p.suffix.lower() in EXTENSIONS):
        relative = path.relative_to(src)
        file_count += 1
        module = relative.parts[0] if len(relative.parts) > 1 else None
        if module not in MODULES:
            report(path, 1, "R1 unknown-module", "file is not inside one of: " + ", ".join(sorted(MODULES)))
            module = None

        for number, text in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            match = INCLUDE_RE.match(text)
            if not match:
                continue
            include_count += 1
            quoted, angle = match.group(1), match.group(2)

            if quoted is not None:
                normalized = quoted.replace("\\", "/")
                first = normalized.split("/")[0]
                if ".." in normalized.split("/") or "/" not in normalized:
                    report(path, number, "R2 include-style", 'include "%s" must be root-relative' % quoted)
                elif first in VENDORED_PREFIXES:
                    if module not in VENDORED_PREFIXES[first]:
                        report(path, number, "R2 include-style",
                               'include "%s" is only allowed in module %s' % (quoted, "/".join(sorted(VENDORED_PREFIXES[first]))))
                elif first not in MODULES:
                    report(path, number, "R2 include-style", 'include "%s" does not start with a module name' % quoted)
                elif module is not None and first not in ALLOWED_DEPS[module]:
                    report(path, number, "R3 module-dependency",
                           "module %s may not depend on module %s" % (module, first))
            else:
                header = angle.replace("\\", "/").split("/")[-1].lower()
                if matches_any(header, D3D9_PATTERNS):
                    report(path, number, "R5 d3d9-forbidden", "<%s> is forbidden" % angle)
                elif matches_any(header, DIRECT3D_PATTERNS) and module != "render":
                    report(path, number, "R4 direct3d-outside-render", "<%s> is only allowed in module render" % angle)
                if header in PLATFORM_HEADERS and module not in PLATFORM_MODULES:
                    report(path, number, "R6 platform-header",
                           "<%s> is only allowed in modules %s" % (angle, ", ".join(sorted(PLATFORM_MODULES))))

    return file_count, include_count, violations


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parent.parent)
    args = parser.parse_args()

    file_count, include_count, violations = check(args.root.resolve())
    for violation in violations:
        print(violation)
    print("check_module_deps: %d files, %d includes, %d violations" % (file_count, include_count, len(violations)))
    return 1 if violations else 0


if __name__ == "__main__":
    sys.exit(main())
