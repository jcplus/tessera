"""Pack the local water model into the build."""
import json
import math
from pathlib import Path
import sys

source, output = map(Path, sys.argv[1:])
weights = json.loads(source.read_text())["weights"] if source.is_file() else {}
shapes = {"flux": [(18, 28), (28, 28), (28, 6)],
          "water": [(6, 12), (12, 12), (12, 12)],
          "cau": [(25, 8), (201, 16), (16, 1)]}
lines = ["#pragma once", "#include <array>", "#include <string_view>", "namespace tessera::water_model {"]
for name, spec in shapes.items():
    layers = weights.get(name, [])
    if weights and [(l["i"], l["o"]) for l in layers] != spec:
        raise ValueError("incompatible local water model: " + name)
    flat = []
    for l in layers:
        if len(l["w"]) != l["i"] * l["o"] or len(l["b"]) != l["o"]:
            raise ValueError("invalid local water model layer length: " + name)
        flat.extend(l["w"] + l["b"])
    if any(not math.isfinite(v) or abs(v) > 100 for v in flat):
        raise ValueError("invalid local water model coefficient: " + name)
    if name == "flux":
        j = json.dumps(layers, separators=(",", ":")) if layers else ""
        lines.append(f'inline constexpr std::string_view flux = R"({j})";')
    else:
        packed = ",".join(format(float(v), ".9e") + "f" for v in flat)
        lines.append(f"inline constexpr std::array<float, {len(flat)}> {name} = {{{packed}}};")
lines.append("}")
new = "\n".join(lines) + "\n"
if not output.exists() or output.read_text() != new:
    output.write_text(new)
