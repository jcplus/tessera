"""What each engine's source touches of the shared state, to hold against what it declares."""
import glob
import os
import re

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
NAME = re.compile(r'"([a-z]+\.[a-z_]+)"')
FUNCTION = re.compile(r"^[A-Za-z][^\n;]*?\b(\w+)\([^;{]*\)[^;{]*\{(.*?)^\}", re.M | re.S)
CONTEXT = {"ctx.height(": "terrain.height", "ctx.depth(": "hydro.depth"}


def text(paths):
    """The sources without comments and without what they declare about themselves."""
    out = "\n".join(open(p, encoding="utf-8").read() for p in sorted(paths))
    out = re.sub(r"(?m)^\s*//.*$|\s//\s.*$", "", out)
    out = re.sub(r'(?s)declare\(d, R"J\(.*?\)J".*?\);', "", out)
    return re.sub(r'(?m)^.*d\["(reads|writes)"\].*$', "", out)


def names(code, known):
    found = {n for n in NAME.findall(code) if n in known}
    return found | {name for call, name in CONTEXT.items() if call in code}


def helpers(known):
    """Shared functions and what each reads, through the functions it calls."""
    bodies = {}
    for path in [p for part in ("kernel", "plant") for p in glob.glob(os.path.join(ROOT, "src", part, "*.cpp"))]:
        for name, body in FUNCTION.findall(text([path])):
            if name not in ("height", "depth"):  # of the context, see CONTEXT
                bodies[name] = bodies.get(name, "") + body
    reads = {f: names(b, known) for f, b in bodies.items()}
    grew = True
    while grew:
        grew = False
        for f, body in bodies.items():
            for g in reads:
                if g != f and not reads[g] <= reads[f] and re.search(r"\b%s\(" % g, body):
                    reads[f] |= reads[g]
                    grew = True
    return {f: r for f, r in reads.items() if r}


def touched(engine, known, kernel, mesh):
    """Shared names in the sources of an engine; mesh: built to collide with the walls of buildings."""
    code = text(glob.glob(os.path.join(ROOT, "engines", engine, "*.[ch]pp")))
    if not mesh:
        code = re.sub(r"(?s)#ifdef TESSERA_(?:MESH_COLLISION|WITH_JOLT)\b.*?#(?:else|endif)", "", code)
    # Submitting a mesh is not a call to the terrain helper named add.
    code = code.replace("scene.add(", "scene.submit_mesh(")
    found = names(code, known)
    for f, reads in kernel.items():
        if re.search(r"\b%s(?: \w+)?\(" % f, code):  # called, or set up as a variable
            found |= reads
    return found


def plain(entries):
    """Names of channels and records, without the remarks that follow some of them."""
    return {e.split(" ")[0] for e in entries if re.fullmatch(r"[a-z]+\.[a-z_]+", e.split(" ")[0])}


def readers(branches):
    """output -> engines other than its own that declare to read it."""
    out = {}
    for engine, d in branches.items():
        for name in plain(d.get("reads", [])):
            if name.split(".")[0] != engine:
                out.setdefault(name, []).append(engine)
    return out


# Outputs meant for other engines that none reads yet, and the entry of the
# iteration plan that closes the gap. An entry that is closed has to go.
OPEN = {}


def faults(branches):
    """What is wrong with the declarations, one line each."""
    owned = {n: (e, o) for e, d in branches.items() for n, o in d.get("outputs", {}).items()}
    known, read, out = set(owned), readers(branches), []
    for name, (engine, o) in owned.items():
        if name.split(".")[0] != engine:
            out.append("%s declares %s, which is not its own" % (engine, name))
        if o.get("kind") not in ("channel", "rows", "list", "object", "table") or not o.get("holds") or not o.get("when"):
            out.append("%s lacks kind, holds or when" % name)
        by = read.get(name, [])
        if o.get("for") == "engines" and not by and name not in OPEN:
            out.append("%s is for engines and none reads it" % name)
        elif o.get("for") in ("host", "internal") and by:
            out.append("%s is %s, yet read by %s" % (name, o["for"], ", ".join(by)))
        elif o.get("for") not in ("engines", "host", "internal"):
            out.append("%s does not say whom it is for" % name)
    kernel = helpers(known)
    for engine, d in branches.items():
        reads, writes = plain(d.get("reads", [])), plain(d.get("writes", []))
        for n in (reads | writes) - known:
            out.append("%s names %s, which nothing puts out" % (engine, n))
        used = touched(engine, known, kernel, branches["physics"].get("building_collision") == "mesh")
        for n in used - reads - writes:
            out.append("%s uses %s without declaring it" % (engine, n))
        for n in (reads | writes) - used:
            out.append("%s declares %s without using it" % (engine, n))
    return sorted(out)


def misfits(name, spec, value, comps=None):
    """How a channel (flat values and their count a cell) or a record strays from what is declared of it."""
    holds = spec["holds"]
    if spec["kind"] == "channel":
        low, high = spec.get("range", [None, None])
        if comps != len(holds):
            return ["%s has %s values a cell, %d declared" % (name, comps, len(holds))]
        if (low is not None and min(value) < low - 1e-6) or (high is not None and max(value) > high + 1e-6):
            return ["%s runs %g..%g outside %s" % (name, min(value), max(value), [low, high])]
        return []
    if spec["kind"] == "rows":
        return ["%s has rows of %d, %d declared" % (name, len(r), len(holds)) for r in value if len(r) != len(holds)][:1]
    out = []
    for e in [value] if spec["kind"] == "object" else value:
        extra = [k for k in e if k not in holds and k + "?" not in holds]
        short = [k for k in holds if not k.endswith("?") and k not in e]
        if extra or short:
            out.append("%s: undeclared %s, missing %s" % (name, extra, short))
    return out[:1]


def matrix(branches):
    """Markdown: every output, whom it is for and who reads it."""
    read = readers(branches)
    whom = {"engines": "引擎", "host": "宿主", "internal": "内部"}
    out = ["| 输出 | 受众 | 读取它的引擎 |", "| --- | --- | --- |"]
    for d in branches.values():
        for name, o in d.get("outputs", {}).items():
            by = ", ".join("`%s`" % e for e in read.get(name, [])) or ("**暂无**" if o["for"] == "engines" else "—")
            out.append("| `%s` | %s | %s |" % (name, whom[o["for"]], by))
    return out
