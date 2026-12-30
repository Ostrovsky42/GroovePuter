#!/usr/bin/env python3
"""Exercise host_cxx with a real compiler and a private object directory."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def exercise_compiler(root):
    objects = root / "objects"
    objects.mkdir()
    compiler = os.environ.get("GP_REAL_GXX") or shutil.which("g++")
    env = dict(os.environ, GP_REAL_GXX=compiler, GP_HOST_OBJECTS=str(objects))
    wrapper = [sys.executable, str(Path(__file__).resolve().with_name("host_cxx.py"))]
    sources = ["left/part.cpp", "right/part.cpp", "shared.cpp"]
    for side, value in (("left", 1), ("right", 2)):
        (root / side).mkdir()
        (root / side / "part.cpp").write_text(f"int {side}() {{ return {value}; }}\n")
    header = root / "value.h"
    header.write_text("#define VALUE 4\n")
    (root / "shared.cpp").write_text(
        '#include "value.h"\n#ifndef EXTRA\n#define EXTRA 0\n#endif\n'
        "int shared() { return VALUE + EXTRA; }\n"
    )
    for name, bias in (("main.cpp", 0), ("other.cpp", 8)):
        (root / name).write_text(
            "int left(); int right(); int shared();\n"
            f"int main() {{ return left() + right() + shared() + {bias}; }}\n"
        )

    def timestamps():
        return {p: p.stat().st_mtime_ns for p in objects.rglob("*.o")}

    def build(expected, main="main.cpp", *flags, error=None):
        exe = root / "test"
        exe.unlink(missing_ok=True)
        cmd = [*wrapper, "-std=c++17", "-O1", "-I.", *flags, *sources, main, "-o", str(exe)]
        result = subprocess.run(cmd, cwd=root, env=env, capture_output=True, text=True)
        if error:
            assert result.returncode != 0 and not exe.exists(), "build error masked"
            assert error in result.stderr, result.stderr
            return
        assert result.returncode == 0, result.stderr
        assert subprocess.run([exe], cwd=root).returncode == expected, "wrong linked program"

    build(7)
    initial = timestamps()
    assert len(initial) == 4, "expected four distinct translation units"
    build(7)
    assert timestamps() == initial, "unchanged objects were rebuilt"
    build(15, "other.cpp")
    assert len(timestamps().items() & initial.items()) >= 3, "shared objects were rebuilt"
    build(23, "main.cpp", "-DEXTRA=16")
    build(7)
    (root / "broken.cpp").write_text("int missing(); int main() { return missing(); }\n")
    build(None, "broken.cpp", error="missing")
    for dep in objects.glob("*.d"):
        dep.unlink()
    build(7)
    assert len(list(objects.glob("*.d"))) == 4, "reused objects without dependencies"

    # Advance past cached mtimes even on filesystems with coarse timestamps.
    for contents, expected in (("#define VALUE 6\n", 9), ("#error deliberate\n", None)):
        stamp = max(timestamps().values()) + 2_000_000_000
        header.write_text(contents)
        os.utime(header, ns=(stamp, stamp))
        build(expected, error="deliberate" if expected is None else None)

    subprocess.run([*wrapper, "-c", "-fstack-usage", "left/part.cpp", "-o", "stack.o"],
                   cwd=root, env=env, check=True)
    assert (root / "stack.o").is_file() and (root / "stack.su").stat().st_size


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        exercise_compiler(Path(temp))
    print("Host compiler object reuse and invalidation: PASS")
