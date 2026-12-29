#!/usr/bin/env python3
"""Mirrorz: draw and check the skin. Skin-only preview. Use build_all.py for a complete build.

    python tools/build_skin.py     params.json -> skins/ + docs/skin-preview/ -> map check -> UI preview -> logo check

The 3D page is baked separately (python tools/stomp3d/bake.py, needs Blender and shapely); tools/chassis/ holds the
result, so this needs only Pillow and numpy.
"""
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
sys.path.insert(0, HERE)
import params as T  # noqa: E402

PJSON = os.path.join(PROJ, "build", "params.json")


def step(title, cmd):
    print("== " + title, flush=True)
    if subprocess.call(cmd, cwd=SDK) != 0:
        sys.exit("FAILED: " + title)


def check_map():
    """The Q-Links follow the tables, and every parameter has a control on a page."""
    print("== Q-Link order and reachable parameters", flush=True)
    load = lambda n: json.load(open(os.path.join(PROJ, "skins", n), encoding="utf-8"))  # noqa: E731
    maps = load("Q-Links.json")["Screen Mode Q-Links"]["map"]
    for m, cols in zip(maps, (T.COLUMNS, T.BENT)):
        got = [[m["Q-Links"]["Q-Link %d" % (13 + c - 4 * r)] for r in range(4)] for c in range(len(cols))]
        want = [[T.NAMES.index(p) for p in col] for col in cols]
        used = sum(v >= 0 for v in m["Q-Links"].values())
        if got != want or m["Bank Direction"] != "Column" or used != sum(map(len, cols)):
            sys.exit("FAILED: tab %s Q-Links are %s, the table says %s" % (m["Tab"], got, want))
    bound = set()
    for tab in load("TUI.json")["pageData"]["tabs"]:
        text = json.dumps(tab["componentDefinition"])
        bound |= {i for i in range(len(T.NAMES)) if '"Parameter %d"' % i in text}
    missing = [n for i, n in enumerate(T.NAMES) if i not in bound]
    if missing:
        sys.exit("FAILED: no control for " + ", ".join(missing))
    print("OK: %d parameters, all on a page; %d + %d Q-Links in column order" % (len(T.NAMES), len(sum(T.COLUMNS, [])), len(sum(T.BENT, []))))


def check_steps():
    """One tap on the MODE toggle: every choice has exactly one touch area, it leads to the next choice, and no other control lies under it."""
    print("== one-tap key", flush=True)
    with open(os.path.join(PROJ, "skins", "TUI.json"), encoding="utf-8") as f:
        page = json.load(f)["pageData"]["tabs"][0]["componentDefinition"]
    kids = []

    def walk(o):
        if isinstance(o, dict):
            if "componentData" in o:
                kids.append(o)
            for v in o.values():
                walk(v)
        elif isinstance(o, list):
            for v in o:
                walk(v)
    walk(page)
    touch, steps = [], {}
    for k in kids:
        c, b = k["componentData"], k["bounds"]
        if c["type"] == "Image":
            continue
        box = tuple(map(int, b["bounds"].split()))
        when = b.get("additionalInvalidatingHandles")
        if " next " in c["name"]:
            _, i, n, h = when[0].split("/")
            p = T.NAMES[int(h.split()[1])]
            if len(when) != 1 or k["handle remapping"]["map"] != [{"key": "Data", "value": h}] or not int(n) == len(T.CHOICES[p]) == c["data"]["numButtonsInGroup"]:
                sys.exit("FAILED: %s is bound wrongly" % c["name"])
            steps.setdefault(p, []).append((int(i), c["data"]["buttonId"], box))
        else:
            touch.append((c["name"], box))
    hit = lambda a, b: min(a[0] + a[2], b[0] + b[2]) > max(a[0], b[0]) and min(a[1] + a[3], b[1] + b[3]) > max(a[1], b[1])  # noqa: E731
    if sorted(steps) != ["Mode"]:
        sys.exit("FAILED: stepping controls are %s" % sorted(steps))
    for p, rows in steps.items():
        n = len(T.CHOICES[p])
        if {i: to for i, to, _ in rows} != {i: (i + 1) % n for i in range(n)} or len(rows) != n or len({b for _, _, b in rows}) != 1:
            sys.exit("FAILED: %s does not step through all its choices: %s" % (p, rows))
        box = rows[0][2]
        under = [t for t, b in touch if hit(box, b)] + [q for q, r in steps.items() if q != p and hit(box, r[0][2])]
        if under:
            sys.exit("FAILED: the touch area of %s covers %s" % (p, under))
        print("OK: %-6s %s, %d x %d px, covers nothing" % (p, " > ".join(T.CHOICES[p] + T.CHOICES[p][:1]), box[2], box[3]))


def stage():
    """preview_ui.py and the validator read a built plugin folder. This stage holds the skin only (no library): not installable."""
    out = os.path.join(PROJ, "build", "skin-stage")
    shutil.rmtree(out, ignore_errors=True)
    shutil.copytree(os.path.join(PROJ, "skins"), os.path.join(out, "Plugin Skins"))
    shutil.copy(os.path.join(PROJ, "plugin.json"), out)
    return out


def validate_skin(out):
    """The SDK validator's own skin and Knob FX checks (its library checks need a build)."""
    print("== SDK validator, skin part", flush=True)
    sys.path.insert(0, os.path.join(SDK, "tools"))
    import validate as V
    rep = V.Report()
    V.check_skins(rep, os.path.join(out, "Plugin Skins"), len(T.NAMES))
    V.check_knob_fx(rep, json.load(open(os.path.join(out, "plugin.json"), encoding="utf-8")), json.load(open(PJSON, encoding="utf-8")))
    print("validator: %d errors, %d warnings" % (rep.errors, rep.warnings))
    if rep.errors or rep.warnings:
        sys.exit("FAILED: SDK validator, skin part")


def main():
    py = sys.executable
    T.write(PJSON)
    step("skin", [py, os.path.join(HERE, "make_skin.py"), PJSON, os.path.join(PROJ, "skins"), "--preview", os.path.join(PROJ, "docs", "skin-preview")])
    check_map()
    check_steps()
    out = stage()
    step("UI preview", [py, os.path.join(SDK, "tools", "preview_ui.py"), out, "--params", PJSON])
    validate_skin(out)
    step("logo check", [py, os.path.join(SDK, "plugins", "GreasyCratez-Handbook", "tools", "logo_check.py"), PROJ])


if __name__ == "__main__":
    main()
