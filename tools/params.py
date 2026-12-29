#!/usr/bin/env python3
"""params.py - Mirrorz's parameters for the skin (order, names, defaults, demo texts; src/Mirrorz.cpp is the master and make_skin.py compares). For standalone skin previews this file writes build/params.json, which the SDK's build would otherwise get from the plugin.

    python tools/params.py [out.json]
Order and ids are permanent once released.
MIT, (c) 2026 GreasyCratez.
"""
import json
import math
import os
import sys

NAME, UID = "Mirrorz", "Mrrz"


def lin(lo, hi, v):
    return (v - lo) / (hi - lo)


def log(lo, hi, v):
    return math.log(v / lo) / math.log(hi / lo)


def num(id, name, lo, hi, default, unit, text, curve=lin, whole=True):
    return dict(id=id, name=name, label=unit, display=text, default=round(curve(lo, hi, default), 6), kind="int" if whole else "float", choices=[], min=lo, max=hi)


def pick(id, name, choices, default=0, kind="choice"):
    return dict(id=id, name=name, label="", display=choices[default], default=round(default / (len(choices) - 1), 6), kind=kind, choices=list(choices))


PARAMS = [
    num("level", "Level", -24, 12, 0, "dB", "0.0", whole=False),
    num("mix", "Mix", 0, 100, 45, "%", "45"),
    num("amount", "Amount", 0, 100, 40, "", "40 ct"),
    pick("mode", "Mode", ("Detune", "Flutter", "Shift")),
    num("voices", "Voices", 0, 100, 50, "", "Both"),
    num("animate", "Animate", 0, 100, 38, "%", "38"),
    pick("on", "Engage", ("Off", "On"), 1, "bool"),
    num("attack", "Attack", 0, 100, 50, "%", "50"),
    num("release", "Release", 0, 100, 50, "%", "50"),
    num("sense", "Sense", -12, 12, 0, "", "0 dB"),
    num("glide", "Glide", 0, 100, 0, "%", "0"),
    num("width", "Width", 0, 100, 0, "%", "0"),
    num("low_keep", "Low Keep", 0, 100, 0, "", "Off"),
    num("tone", "Tone", 0, 100, 50, "", "Flat"),
    pick("hold", "Hold", ("Off", "On"), 0, "bool"),
    pick("shift_free", "Shift Free", ("Off", "On"), 0, "bool"),
    # BENT
    num("b_blind", "Blind", 0, 100, 0, "%", "0"),
    num("b_stuck", "Stuck", 0, 100, 0, "%", "0"),
    num("b_crack", "Crack", 0, 100, 0, "%", "0"),
    num("b_starve", "Starve", 0, 100, 0, "%", "0"),
    num("b_flip", "Flip", 0, 100, 0, "%", "0"),
    num("b_loop", "Loop", 0, 100, 0, "%", "0"),
    pick("b_bits", "Bits", ("Full", "8", "5")),
    pick("b_bend", "Bend", ("Off", "On"), 0, "bool"),
]
NAMES = [p["name"] for p in PARAMS]
CHOICES = {p["name"]: p["choices"] for p in PARAMS if p["kind"] == "choice"}
BOOLS = [p["name"] for p in PARAMS if p["kind"] == "bool"]
DEFAULTS = {p["name"]: p["default"] for p in PARAMS}
TEXTS = {p["name"]: (p["display"] + (" " + p["label"] if p["label"] else "")) for p in PARAMS}

# the Q-Link columns, top to bottom: PEDAL, then BENT
COLUMNS = [["Mode", "Amount", "Animate", "Voices"], ["Attack", "Release", "Sense", "Glide"], ["Mix", "Width", "Low Keep", "Tone"], ["Engage", "Hold", "Shift Free", "Level"]]
BENT = [["Blind", "Stuck", "Crack", "Starve"], ["Flip", "Loop", "Bits", "Bend"]]


def write(path):
    keys = ("index", "id", "name", "label", "display", "default", "automatable", "kind", "choices", "min", "max")
    rows = []
    for i, p in enumerate(PARAMS):
        p = dict(p, index=i, automatable=True)
        rows.append({k: p[k] for k in keys if k in p and not (k in ("min", "max") and p["kind"] == "float")})
    data = dict(name=NAME, vendor="GreasyCratez", uid=UID, uidInt=int.from_bytes(UID.encode(), "big"), version=1, isInstrument=False, numInputs=2, numOutputs=2,
                numPrograms=0, mpe=False, programs=[], params=rows)
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(data, f, indent=2)
        f.write("\n")


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "build", "params.json")
    write(out)
    print("params: %d written to %s" % (len(PARAMS), out))
