#!/usr/bin/env python3
"""Clear Skies: rank the shaders of a dump by how much they look like a tone-mapping composite.

    python3 tools/dump_report.py <clearskies-dump folder> [--top 25] [--show HASH]

The layer writes the dump with dump = 1 under [debug] in clearskies.ini (or CLEARSKIES_DUMP=1): every small fragment
shader the game creates, as <hash>.spv. This reads the SPIR-V itself (no SPIR-V tools needed) and scores each shader by
what tone-mapping composites tend to have: few textures, an exp/exp2/pow/log curve, luma weights, sRGB or gamma
constants, known tone-map curves' constants (ACES, Uncharted 2, Reinhard's 1/(1+x)), a large clamp. The top of the list
is where to look; --show prints one shader's textures, functions and constants, for writing its game profile's
matcher in src/clearskies_layer.c.
"""
import argparse
import math
import os
import struct
import sys

# GLSL.std.450 instructions worth noticing in a tone map
EXT = {26: "pow", 27: "exp", 28: "log", 29: "exp2", 30: "log2", 31: "sqrt", 37: "fmin", 40: "fmax", 43: "fclamp",
       46: "mix", 49: "smoothstep"}
CURVE = {"pow", "exp", "exp2", "log", "log2"}

# Constants and what they suggest; (value, label, score)
HINTS = [
    (0.2126, "Rec.709 luma", 2), (0.7152, "Rec.709 luma", 2), (0.0722, "Rec.709 luma", 2),
    (0.299, "Rec.601 luma", 2), (0.587, "Rec.601 luma", 2), (0.114, "Rec.601 luma", 2),
    (0.2989, "BotW luma", 3), (0.5866, "BotW luma", 3),
    (1.442695, "log2(e)", 3), (-1.442695, "-log2(e)", 3),
    (2.2, "gamma 2.2", 2), (0.454545, "1/2.2", 2), (0.416667, "1/2.4 (sRGB)", 2), (12.92, "sRGB", 2),
    (0.0031308, "sRGB", 2), (0.04045, "sRGB", 2), (1.055, "sRGB", 1), (0.055, "sRGB", 1),
    (2.51, "ACES", 3), (2.43, "ACES", 3), (0.59, "ACES", 2), (0.14, "ACES", 2), (0.03, "ACES", 1),
    (0.15, "Uncharted 2", 1), (0.22, "Uncharted 2", 1), (11.2, "Uncharted 2 white", 3),
    (10000.0, "large clamp", 2), (65504.0, "fp16 max", 1),
]


def near(a, b):
    return abs(a - b) <= max(1e-6, abs(b) * 2e-5)


def as_float(bits):
    """A 32-bit constant read as a float, or None when it can't be a meaningful one. Ports often write a float
    immediate as an integer constant and bitcast it (uintBitsToFloat), so every 32-bit constant is read this way."""
    v = struct.unpack("<f", struct.pack("<I", bits))[0]
    return v if math.isfinite(v) and (v == 0 or 1e-6 <= abs(v) <= 1e6) else None


def parse(data):
    """Bindings, GLSL.std.450 functions used, 32-bit float constants, whether it has push constants."""
    if len(data) < 20 or len(data) % 4:
        return None
    w = struct.unpack("<%dI" % (len(data) // 4), data)
    if w[0] != 0x07230203:
        return None
    std450, bindings, sets, funcs, consts = None, {}, {}, set(), []
    types, var_type, locs, builtin, interp = {}, {}, {}, {}, {}  # (id -> a short description; variable id -> (storage class, pointer type id))
    push = fragment = False
    i = 5
    while i < len(w):
        wc, op = w[i] >> 16, w[i] & 0xFFFF
        if not wc or i + wc > len(w):
            break
        x = w[i:i + wc]
        if op == 11 and b"GLSL.std.450" in struct.pack("<%dI" % (wc - 2), *x[2:]):
            std450 = x[1]
        elif op == 15 and x[1] == 4:
            fragment = True
        elif op == 43 and wc == 4:  # (32-bit OpConstant of any type: see as_float)
            v = as_float(x[3])
            if v is not None:
                consts.append(v)
        elif op == 71 and wc >= 4 and x[2] == 33:
            bindings[x[1]] = x[3]
        elif op == 71 and wc >= 4 and x[2] == 34:
            sets[x[1]] = x[3]
        elif op == 71 and wc >= 4 and x[2] == 30:
            locs[x[1]] = x[3]
        elif op == 71 and wc >= 4 and x[2] == 11:
            builtin[x[1]] = {15: "FragCoord", 23: "SamplePosition"}.get(x[3], "builtin %d" % x[3])
        elif op == 71 and wc >= 3 and x[2] in (13, 14):
            interp[x[1]] = "noperspective" if x[2] == 13 else "flat"
        elif op == 23 and wc >= 4:  # OpTypeVector
            types[x[1]] = "vec%d" % x[3]
        elif op == 22:
            types[x[1]] = "float"
        elif op == 59 and wc >= 4:
            var_type[x[2]] = (x[3], x[1])
            if x[3] == 9:
                push = True
        elif op == 25 and wc >= 9:  # OpTypeImage: dim, depth, arrayed, ms, sampled
            dim = {0: "1D", 1: "2D", 2: "3D", 3: "Cube", 5: "Buffer"}.get(x[3], "?")
            types[x[1]] = dim + ("Array" if x[5] else "") + ("MS" if x[6] else "") + (" storage" if x[7] == 2 else "")
        elif op == 27 and wc >= 3:  # OpTypeSampledImage
            types[x[1]] = "sampler" + types.get(x[2], "?")
        elif op == 26:
            types[x[1]] = "sampler"
        elif op == 30:
            types[x[1]] = "struct"
        elif op == 28 and wc >= 4:  # OpTypeArray
            types[x[1]] = types.get(x[2], "?") + "[]"
        elif op == 32 and wc >= 4:  # OpTypePointer
            types[x[1]] = types.get(x[3], "?")
        elif op == 12 and wc >= 5 and x[3] == std450 and x[4] in EXT:
            funcs.add(EXT[x[4]])
        i += wc
    binds = sorted((sets.get(k, 0), b) for k, b in bindings.items())
    storage = {0: "", 2: "uniform buffer ", 12: "storage buffer "}
    kinds = {(sets.get(k, 0), b): (storage.get(var_type.get(k, (0, 0))[0], "") + types.get(var_type.get(k, (0, 0))[1], "?"))
             for k, b in bindings.items()}
    io = []
    for k, (sc, t) in var_type.items():
        if sc in (1, 3):
            where = builtin.get(k) or ("location %d" % locs[k] if k in locs else "?")
            io.append("%s %s %s%s" % ("in" if sc == 1 else "out", where, types.get(t, "?"),
                                      " " + interp[k] if k in interp else ""))
    return {"fragment": fragment, "bindings": binds, "kinds": kinds, "io": sorted(io), "funcs": funcs, "consts": consts, "push": push,
            "words": len(w)}


def score(info):
    s, why = 0, []
    nb = len(info["bindings"])
    if 1 <= nb <= 4:
        s += 3 - max(0, nb - 2)
    curve = info["funcs"] & CURVE
    if curve:
        s += 3
        why.append("+".join(sorted(curve)))
    seen = set()
    for c in info["consts"]:
        if not math.isfinite(c):
            continue
        for v, label, pts in HINTS:
            if near(c, v) and label not in seen:
                seen.add(label)
                s += pts
                why.append(label)
    if info["words"] > 6000:
        s -= 3  # (composites are short; big shaders are materials)
    return s, why


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("dump")
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("--show", help="one shader's details, by its hash")
    a = ap.parse_args()
    if not os.path.isdir(a.dump):
        sys.exit("no such folder: %s" % a.dump)
    if a.show:
        path = os.path.join(a.dump, a.show.lower().removesuffix(".spv") + ".spv")
        with open(path, "rb") as f:
            info = parse(f.read())
        if not info:
            sys.exit("not SPIR-V: %s" % path)
        print("%s: %d words, push constants: %s" % (os.path.basename(path), info["words"], "yes" if info["push"] else "no"))
        print("bindings (set/binding):", ", ".join("%d/%d %s" % (b[0], b[1], info["kinds"][b]) for b in info["bindings"]) or "none")
        print("inputs and outputs:", ", ".join(info["io"]) or "none")
        print("functions:", ", ".join(sorted(info["funcs"])) or "none")
        print("float constants:", ", ".join("%g (0x%08x)" % (c, struct.unpack("<I", struct.pack("<f", c))[0])
                                             for c in sorted(set(info["consts"]))))
        return
    rows = []
    for name in sorted(os.listdir(a.dump)):
        if not name.endswith(".spv"):
            continue
        with open(os.path.join(a.dump, name), "rb") as f:
            info = parse(f.read())
        if not info or not info["fragment"]:
            continue
        s, why = score(info)
        rows.append((s, name[:-4], info, why))
    rows.sort(key=lambda r: (-r[0], r[2]["words"]))
    print("%d fragment shaders; the most composite-like first:\n" % len(rows))
    print("score  hash      words  bindings              why")
    for s, h, info, why in rows[:a.top]:
        binds = ",".join("%d/%d" % b for b in info["bindings"])
        print("%5d  %s  %5d  %-20s  %s" % (s, h, info["words"], binds, ", ".join(why)))
    if rows:
        print("\n--show <hash> prints one shader's constants for its matcher.")


if __name__ == "__main__":
    main()
