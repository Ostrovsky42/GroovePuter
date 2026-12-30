#!/usr/bin/env python3
"""Share translation units within one Core run. Always link the requested binary."""
import hashlib
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys


# Only the host suites' simple g++ FLAGS SOURCES [LIBS] -o OUTPUT form.
# Leave other calls (including -c, stack reports and mixed inputs) to g++.
FLAG = re.compile(
    r"-std=c\+\+(17|20)|-O[0123]|-g|-w|-W(all|extra|error|vla|no-[\w+-]+)"
    r"|-I[\w./+-]+|-D\w+(=\w+)?|-fno-omit-frame-pointer"
    r"|-f(no-sanitize-recover|sanitize)=[a-z,]+"
)
SOURCE = re.compile(r"[\w./+][\w./+-]*\.cpp")


def split_args(args):
    if len(args) < 6 or args[-2] != "-o":
        return None
    i = 0
    while i < len(args) - 2:
        if args[i] == "-include" and args[i + 1] in ("arduino_compat.h", "bits/stdc++.h"):
            i += 2
        elif FLAG.fullmatch(args[i]):
            i += 1
        else:
            break
    end = i
    while end < len(args) - 2 and SOURCE.fullmatch(args[end]):
        end += 1
    if end - i < 4 or any(lib not in ("-lSDL2", "-lSDL2_gfx") for lib in args[end:-2]):
        return None
    return args[:i], args[i:end], args[end:]


def build_objects(cxx, flags, sources, root):
    # The spelling of the source path matters for __FILE__. Keep the exact
    # compiler, working directory, include search paths and ordered flags.
    inputs = [cxx, os.getcwd(), os.getenv("CPATH", ""), os.getenv("CPLUS_INCLUDE_PATH", ""), *flags]
    prefix = "\0".join(inputs) + "\0"
    objects = [
        str(root / (hashlib.sha256((prefix + s).encode()).hexdigest() + ".o"))
        for s in sources
    ]
    rules = [".DELETE_ON_ERROR:", "all: " + " ".join(objects)]
    for src, obj in dict.fromkeys(zip(sources, objects)):
        # GCC writes the corresponding .d file including forced/system headers.
        dep = Path(obj).with_suffix(".d")
        if dep.is_file():
            rules.append(f"include {dep}")
        else:
            Path(obj).unlink(missing_ok=True)
        command = shlex.join([cxx, *flags, "-MD", "-MP", "-c", src, "-o", obj])
        rules.extend([f"{obj}: {src}", "\t" + command])
    jobs = min(4, len(os.sched_getaffinity(0)))
    result = subprocess.run(
        ["make", "-s", "-rR", "-j", str(jobs), "-f", "-", "all"],
        input="\n".join(rules) + "\n", text=True,
    )
    if result.returncode:
        sys.exit(result.returncode)
    return objects


def main(args):
    cxx = os.environ["GP_REAL_GXX"]
    root = Path(os.environ["GP_HOST_OBJECTS"])
    parts = split_args(args)
    if parts and all(re.fullmatch(r"/[\w./+-]+", p) for p in (cxx, str(root))):
        flags, sources, tail = parts
        objects = build_objects(cxx, flags, sources, root)
        args = [*flags, *objects, *tail]
    os.execv(cxx, [cxx, *args])


if __name__ == "__main__":
    main(sys.argv[1:])
