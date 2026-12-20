#!/usr/bin/env python3
"""Writes the Vulkan twin of engines/render/surface.inl into raster.comp.

    python3 tools/shader_twin.py          write
    python3 tools/shader_twin.py --check  fail if it is out of date
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent / "engines" / "render"
BEGIN, END = "// surface.inl begins\n", "// surface.inl ends\n"


def twin():
    code = (ROOT / "surface.inl").read_text().split("SURFACE_LAWS(\n", 1)[1].rsplit("\n)", 1)[0]
    for a, b in ((r"static inline ", ""), (r"device const float\* (q|depth), ", ""), (r"constant float\* m", "float m[16]"),
                 (r"float([234])\b", r"vec\1"), (r"\((q|depth), ", "("), (r"\(m, depth, ", "(m, "), (r"\bq\[", "around["), (r"\bdepth\[", "openMap["),
                 (r"\batan2\(", "atan("), (r"(?<![\w.])\.(\d)", r"0.\1"), (r"(\d)\.f\b", r"\1.0"), (r"(\d)f\b", r"\1")):
        code = re.sub(a, b, code)
    return code + "\n"


def main():
    path = ROOT / "raster.comp"
    text = path.read_text()
    head, rest = text.split(BEGIN)
    old, tail = rest.split(END)
    if "--check" in sys.argv:
        sys.exit(0 if old == twin() else "raster.comp is out of date: run python3 tools/shader_twin.py")
    path.write_text(head + BEGIN + twin() + END + tail)


if __name__ == "__main__":
    main()
