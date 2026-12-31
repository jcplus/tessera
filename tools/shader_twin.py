#!/usr/bin/env python3
"""Writes the Vulkan twins of the laws that CPU and Metal share (.inl files).

    python3 tools/shader_twin.py          write
    python3 tools/shader_twin.py --check  fail if one is out of date
"""
import pathlib
import re
import sys

ENGINES = pathlib.Path(__file__).resolve().parent.parent / "engines"

# The laws, the shader that holds their twin, and what only the laws have:
# tables are handed on there, and are global in the shader.
TWINS = (
    ("render/surface.inl", "render/raster.comp", "SURFACE_LAWS", (
        (r"static inline ", ""), (r"device const float\* (q|depth), ", ""), (r"constant float\* m", "float m[16]"), (r"\((q|depth), ", "("),
        (r"\(m, depth, ", "(m, "), (r"\bq\[", "around["), (r"\bdepth\[", "openMap["),
        (r"device const float\* sunmap, ", ""), (r"\(sunmap, ", "("), (r"\bsunmap\[", "shadowMap["))),
    ("render/march.inl", "render/clouds.comp", "CLOUD_MARCH", (
        (r"static inline float3 three\(.*\n", ""), (r"static inline ", ""), (r"constant Air& a, |device const uint\* (cells|noise), ", ""),
        (r"\(a, (cells, )?(noise, )?", "("), (r"three\((a\.\w+)\)", r"\1.xyz"))),
    ("render/smoke.inl", "render/smoke.comp", "SMOKE_LAWS", ((r"\b(HELP|FIELDS|HERE) ", ""),)),
    ("fire/flow.inl", "fire/flow.comp", "FLOW_LAWS", ((r"\b(HELP|FIELDS|HERE) ", ""),)),
    ("hydro/spray.inl", "hydro/spray.comp", "SPRAY_LAWS", ((r"\b(HELP|FIELDS|HERE) ", ""),)),
    ("hydro/deep.inl", "hydro/deep.comp", "DEEP_LAWS", ((r"\b(HELP|FIELDS|HERE) ", ""),)),
    ("sand/sand.inl", "sand/sand.comp", "SAND_LAWS", ((r"static inline ", ""),)),
)
WORDS = ((r"float([234])\b", r"vec\1"), (r"\batan2\(", "atan("), (r"(?<![\w.])\.(\d)", r"0.\1"), (r"(\d)\.f\b", r"\1.0"), (r"(\d)f\b", r"\1"))


def twin(laws, macro, own):
    code = laws.read_text().split(macro + "(\n", 1)[1].rsplit("\n)", 1)[0]
    for a, b in own + WORDS:
        code = re.sub(a, b, code)
    return code + "\n"


def main():
    for laws, shader, macro, own in TWINS:
        name = laws.split("/")[1]
        begin, end = "// %s begins\n" % name, "// %s ends\n" % name
        path = ENGINES / shader
        head, rest = path.read_text().split(begin)
        old, tail = rest.split(end)
        new = twin(ENGINES / laws, macro, own)
        if "--check" in sys.argv:
            if old != new:
                sys.exit(shader + " is out of date: run python3 tools/shader_twin.py")
        else:
            path.write_text(head + begin + new + end + tail)


if __name__ == "__main__":
    main()
