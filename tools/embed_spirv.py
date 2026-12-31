"""Build named compute pipelines into the kernel, without runtime shader files."""
import pathlib
import struct
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parents[1]
jobs = {
    "probe":  ("src/kernel/vulkan/probe.comp", ["twice"]),
    "coastal": ("engines/hydro/coastal.comp", ["run_coast_faces", "run_coast_budget", "run_coast_update", "run_coast_crest"]),
    "hydro":  ("engines/hydro/transport.comp", ["sources", "outlets", "momentum", "flow", "apply", "boundary"]),
    "coastal_optics": ("engines/render/coastal_caustics.comp", ["coast_caustic_features", "coast_caustic_light"]),
    "render": ("engines/render/raster.comp", ["map", "depth", "winner", "shade"]),
    "clouds": ("engines/render/clouds.comp", ["march_clouds"]),
    "smoke":  ("engines/render/smoke.comp", ["march_smoke"]),
    "spray":  ("engines/hydro/spray.comp", ["run_p2g", "run_grid", "run_g2p"]),
    "fire":   ("engines/fire/flow.comp", ["run_" + s for s in ("advect", "turning", "keeping", "burning", "leaving", "relax", "coarsen", "refine", "press")]),
    "deep":   ("engines/hydro/deep.comp", ["run_" + s for s in ("lay", "bind", "hold", "tie", "owe", "ease", "gather", "settle", "hand_down", "tell")]),
    "sand":   ("engines/sand/sand.comp", ["sand_flux", "sand_share", "sand_apply"]),
}


def build(compiler, output):
    lines = []
    table = []
    with tempfile.TemporaryDirectory() as tmp:
        binary = pathlib.Path(tmp) / "kernel.spv"
        for bundle, (source, kernels) in jobs.items():
            for name in kernels:
                subprocess.run([compiler, "-O", "-DPASS_" + name.upper(), str(root / source),
                                "-o", str(binary)], check=True)
                data = binary.read_bytes()
                if data[:4] != b"\x03\x02\x23\x07" or len(data) % 4:
                    raise ValueError("invalid SPIR-V for " + name)
                key = "spv_" + name
                lines.append("static constexpr uint32_t " + key + "[] = {")
                for start in range(0, len(data), 64):
                    words = struct.iter_unpack("<I", data[start:start+64])
                    lines.append("  " + "".join("0x%08xu," % w for w, in words))
                lines.append("};")
                table.append('  {"%s", "%s", %s, sizeof(%s)},' % (bundle, name, key, key))
    lines += ["static constexpr Shader shaders[] = {", *table, "};"]
    pathlib.Path(output).write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    build(*sys.argv[1:])
