#!/usr/bin/env python3
"""Mirrorz skin: writes the Plugin Skins folder (TUI.json, Q-Links.json, every PNG) from code, plus screen previews.

  PEDAL   the pedal (four knobs, the Mode toggle, the footswitch and lamp) and its deck: the two mirrored voices, and
          four Q-Link columns of four.
  BENT    the circuit-bent board (tools/bent_board.py + tools/bent_spec.py), two Q-Link columns.

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>] [--scene <dir>]
MIT, (c) 2026 GreasyCratez.
"""
import argparse
import json
import math
import os
import shutil
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition, button_data, knob_filmstrip_data, knob_overlay_data, overlay_component)  # noqa: E402
import bent_board  # noqa: E402
import bent_spec  # noqa: E402
import face3d as F  # noqa: E402
import params as T  # noqa: E402
import stomp3d     # noqa: E402
import skin        # noqa: E402

CHASSIS = os.path.join(HERE, "chassis")
CH = None
FONT_SEMI = F.SEMI
VALUE_COL = (246, 240, 232)
SS = 4

PARAMS = T.NAMES
P = {n: i for i, n in enumerate(PARAMS)}
CHOICES, BOOLS, COLUMNS = T.CHOICES, T.BOOLS, T.COLUMNS

DEMO, DEMO_TEXT = T.DEFAULTS, T.TEXTS
DEMO2 = {"Mix": 1.0, "Amount": .85, "Mode": 1.0, "Voices": .1, "Animate": .8, "Engage": 0, "Attack": .2, "Release": .8, "Sense": .75, "Glide": .6, "Width": .9, "Low Keep": .5, "Tone": .2,
         "Hold": 1, "Shift Free": 1, "Level": .7, "Bend": 1}
DEMO2_TEXT = {"Mix": "100 %", "Amount": "11 st", "Voices": "Low 80 %", "Animate": "80 %", "Attack": "20 %", "Release": "80 %", "Sense": "+6 dB", "Glide": "60 %", "Width": "90 %",
              "Low Keep": "190 Hz", "Tone": "Dark 60", "Level": "+1.2 dB"}


def H(name):
    return "Parameter %d" % P[name]


def font(size):
    return ImageFont.truetype(FONT_SEMI, size)


# ------------------------------------------------------------------------------------------------------------------
# The live picture: one line in the middle and the two voices leaving it, mirrored. The further Amount, the further apart.
# ------------------------------------------------------------------------------------------------------------------
LINE_FRAMES = 48


def lines_strip():
    a, b = CH.at(F.TRACE[0] - 4, F.CENTRE_Y - 40), CH.at(F.TRACE[1] + 4, F.CENTRE_Y + 40)
    box = [int(round(a[0])), int(round(a[1])), int(round(b[0] - a[0])), int(round(b[1] - a[1]))]
    w, h = box[2:]
    strip = Image.new("RGBA", (w, h * LINE_FRAMES), F.PINK + (0,))
    x0 = (CH.at(F.TRACE[0], F.CENTRE_Y)[0] - box[0]) * SS
    x1 = (CH.at(F.TRACE[1], F.CENTRE_Y)[0] - box[0]) * SS
    mid = (CH.at(F.TRACE[0], F.CENTRE_Y)[1] - box[1]) * SS
    for f in range(LINE_FRAMES):
        v = f / (LINE_FRAMES - 1)
        im = Image.new("RGBA", (w * SS, h * SS), F.PINK + (0,))
        d = ImageDraw.Draw(im)
        top = (3 + 31 * v) * SS
        for s, col in ((-1, F.WHITE), (1, F.PINK_D)):
            pts = []
            for i in range(161):
                t = i / 160
                ramp = min(1.0, t / .35) ** 2 * (3 - 2 * min(1.0, t / .35))
                wob = 1 + .10 * math.sin(t * 38) * ramp                    # the flutter of the two reading heads
                pts.append((x0 + (x1 - x0) * t, mid + s * (1.6 * SS + top * ramp * wob)))
            d.line(pts, fill=col + (255,), width=int(2.6 * SS), joint="curve")
            x, y = pts[-1]
            d.ellipse([x - 4 * SS, y - 4 * SS, x + 4 * SS, y + 4 * SS], fill=col + (255,))
        strip.paste(im.resize((w, h), Image.LANCZOS), (0, f * h))
    return strip, box


# ------------------------------------------------------------------------------------------------------------------
# Layout table (FLAT page positions; tools/face3d.py builds the 3D scene from it)
# ------------------------------------------------------------------------------------------------------------------
def pill(size, pill_w, pill_h=34, text=None, track=.4):
    """A printed choice; the chosen one sits in a cream pill (the touch area round it stays finger size)."""
    def draw(w, on):
        ink = F.PILL_INK if on else F.WHITE
        im = Image.new("RGBA", (w["w"] * SS, w["h"] * SS), (F.PILL if on else ink) + (0,))
        d = ImageDraw.Draw(im)
        cx, cy = im.width / 2, im.height / 2
        if on:
            d.rounded_rectangle([cx - pill_w * SS / 2, cy - pill_h * SS / 2, cx + pill_w * SS / 2, cy + pill_h * SS / 2], radius=7 * SS, fill=F.PILL + (255,))
        f = ImageFont.truetype(FONT_SEMI, int(size * SS))
        x = cx - stomp3d.text_width(FONT_SEMI, int(size * SS), text, track * SS) / 2
        for c in text:
            d.text((x, cy + size * SS * .35), c, font=f, fill=ink + (255,), anchor="ls")
            x += f.getlength(c) + track * SS
        return im.resize((w["w"], w["h"]), Image.LANCZOS)
    return draw


def face_widgets():
    wg = []
    for p, x, y in F.FACE_KNOBS:
        wg.append(dict(kind="knob", id="face " + p, param=p, cx=x, cy=y, wy=None, size=F.CASE_KNOB, style="case"))
    wg.append(dict(kind="lever", id="face Mode", param="Mode", cx=F.TOGGLE[0], cy=F.TOGGLE[1], pos=(-1, 0, 1), s=.92))
    wg.append(dict(kind="led", param="Engage", id="lamp Engage", cx=F.LED[0], cy=F.LED[1], r=10, strip="led_engage.png", frames=2, glow_box=56,
                   colors=[(255, 70, 150)], off=(196, 196, 204)))
    wg.append(dict(kind="stomp", id="stomp Engage", param="Engage", cx=F.FOOT[0], cy=F.FOOT[1], size=F.FOOT[2]))

    def knob(p, x, y):
        wg.append(dict(kind="knob", param=p, cx=x + F.KX, cy=y, wx=x + F.VX, wy=y + 15, size=F.DECK_KNOB, style="deck", ww=F.WIN_W, wh=F.WIN_H,
                       label=p.upper(), label_at=(x + F.VX, y - 19)))

    def words(p, c, r, names, size, widths, gap):
        x, y, n = F.COLS[c], F.ROWS[r], len(names)
        left = x - sum(widths) / 2
        for i, t in enumerate(names):
            w = widths[i]
            wg.append(dict(kind="legend", param=p, idx=i, n=n, x=left + sum(widths[:i]), y=y - 12, w=w, h=50, text=t, size=size, track=.4,
                           draw_img=pill(size, w - gap + 1, text=t), img="%s_%d" % (p.lower(), i)))
        wg[-1].update(label=p.upper(), label_at=(x, y - 28))

    def key(p, c, r, off, on):
        x, y = F.COLS[c], F.ROWS[r]
        name = p.lower().replace(" ", "_")
        wg.append(dict(kind="button", param=p, cx=x, cy=y + 13, w=128, h=48, sizes=[21], text=off, text_on=on, lit=(232, 80, 130), ink=F.WHITE, ink_on=F.PILL_INK,
                       off="key_%s_off.png" % name, on="key_%s_on.png" % name, pad=10, pad_y=10, pure=1.0, glow=.55, label="SHIFT" if p == "Shift Free" else p.upper(), label_at=(x, y - 28)))

    for c, col in enumerate(COLUMNS):
        for r, p in enumerate(col):
            if p == "Mode":
                words(p, c, r, ("DETUNE", "FLUTTER", "SHIFT"), 18.5, (68, 82, 56), 5)
            elif p == "Engage":
                key(p, c, r, "BYPASS", "ON")
            elif p == "Hold":
                key(p, c, r, "OFF", "HELD")
            elif p == "Shift Free":
                key(p, c, r, "STEPS", "FREE")
            else:
                knob(p, F.COLS[c], F.ROWS[r])
    return wg


def extra_widgets(face):
    """The parts that are ours to place: the two voices, and the toggle's touch areas."""
    film, box = lines_strip()
    out = [dict(kind="film", name="voice lines", param="Amount", box=box, strip="voices.png", frames=LINE_FRAMES, film=film)]
    # the toggle steps on one tap: one touch area per choice, stacked; only the one of the present choice is there, and it picks the next
    x, y = F.TOGGLE
    # Shift Free only works in Shift: in the other two modes a dark key takes its place and says so (a tap there changes nothing)
    key = next(w for w in face if w["param"] == "Shift Free")
    for i in range(2):
        out.append(dict(kind="cover", param="Mode", idx=i, n=3, box=key["box"], key=key))
    for i in range(3):
        out.append(dict(kind="next", param="Mode", idx=i, n=3, box=CH.rect(x - 34, y - 38, 68, 64)))
    return out


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
R = "%d %d %d %d"
BGC = "ff5e4330"                                       # the desk's brown, so a late picture never flashes grey


def film_image(image, frames):
    return obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", image), ("numFrames", frames), ("handleName", "Data"))


def is_deck(w):
    return w.get("cx", w.get("x", 0)) > F.DECK[0] and not str(w.get("id", "")).startswith(("face", "stomp", "lamp"))


def frames_of(face, extra):
    parts = [w for w in face if is_deck(w)]
    return [skin.qrect(parts, c, pad=2, ch=CH) for c in COLUMNS]


def no_repeats(definitions, names):
    """A component name used twice (also on another page) shows stray values on the MPC: stop."""
    for what, got in (("component definition", definitions), ("control", names)):
        twice = sorted({n for n in got if got.count(n) > 1})
        if twice:
            sys.exit("make_skin: %s name used twice: %s" % (what, ", ".join(twice)))


def build_tui(face, extra, cell_defs):
    defs = list(cell_defs.items())
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), BGC)))
    children = []
    for w in extra:
        if w["kind"] == "slide":                           # a picture you can drag
            bw, bh = w["box"][2:]
            defs.append((w["name"], component_definition(skin._acts("knob overlay"), [entry("head", "Knob", knob_filmstrip_data(w["strip"], w["frames"], drag="Horizontal"),
                         "0 0 %d %d" % (bw, bh), "No", "Show", "Always")], "00000000")))
        if w["kind"] == "film":
            children.append(entry(w["name"], "Image", film_image(w["strip"], w["frames"]), R % tuple(w["box"]), "No", "Hide", "Always", remap=[("Data", H(w["param"]))]))
    for w in extra:
        if w["kind"] == "slide":
            children.append(entry(w["name"] + " slide", w["name"], obj(("version", 1), ("handleName", "Data")), R % tuple(w["box"]), "Yes", "Hide", "Always", remap=[("Data", H(w["param"]))]))
    order = {"led": 0, "lever": 1, "knob": 1, "legend": 2, "button": 3, "stomp": 4}
    for w in sorted(face, key=lambda w_: order[w_["kind"]]):
        remap = [("Data", H(w["param"]))]
        if w["kind"] == "legend":
            children.append(entry("%s%s %d" % ("face " if w.get("face") else "", w["param"], w["idx"]), "Button", button_data(w["img"] + "_on.png", w["img"] + "_off.png", w["idx"], w["n"]),
                                  R % (w["x"], w["y"], w["w"], w["h"]), "No", "Hide", "Always", remap=remap))
        elif w["kind"] == "lever":                         # the toggle's picture; its touch areas come last
            children.append(entry(w["id"], "Image", film_image(w["strip"], w["frames"]), R % tuple(w["box"]), "No", "Hide", "Always", remap=remap))
        else:                                              # the Shift Free key is there in Shift only; its covers are there in the other modes
            children.append(skin.entry_for(w, H, remap, ["IndexedEnabling/2/3/" + H("Mode")] if w["param"] == "Shift Free" else None))
    for w in extra:
        if w["kind"] == "cover":
            children.append(entry("%s cover %d" % (w["key"]["param"], w["idx"]), "Button", button_data("key_shift_only.png", "key_shift_only.png", w["idx"], w["n"]), R % tuple(w["box"]),
                                  "No", "Hide", "Always", remap=[("Data", H(w["param"]))], invalidating=["IndexedEnabling/%d/%d/%s" % (w["idx"], w["n"], H(w["param"]))]))
        if w["kind"] == "next":
            children.append(entry("%s next %d" % (w["param"], w["idx"]), "Button", button_data("clear.png", "clear.png", (w["idx"] + 1) % w["n"], w["n"]), R % tuple(w["box"]),
                                  "No", "Hide", "Always", remap=[("Data", H(w["param"]))], invalidating=["IndexedEnabling/%d/%d/%s" % (w["idx"], w["n"], H(w["param"]))]))
    rects = frames_of(face, extra)
    tabs = [obj(("version", 1), ("tabName", "PEDAL"), ("fnKeyIndex", 0), ("fnKeySubIndex", 0),
                ("componentDefinition", component_definition([], children, BGC, bg_image="bg_pedal.png")), ("qlinkBoundsData", rects))]
    bdefs, bchildren, brects = bent_board.tui_page(bent_spec.SPEC, H)
    defs.extend(bdefs.items())
    tabs.append(obj(("version", 1), ("tabName", "BENT"), ("fnKeyIndex", 1), ("fnKeySubIndex", 0),
                    ("componentDefinition", component_definition([], bchildren, "ff120f0c", bg_image="bg_bent.png")), ("qlinkBoundsData", brects)))
    replacements = [obj(("key", H(n)), ("value", list(c))) for n, c in CHOICES.items()]
    replacements += [obj(("key", H(n)), ("value", ["Off", "On"])) for n in BOOLS]
    no_repeats([k for k, _ in defs], [dict(dict(c)["componentData"])["name"] for c in children + bchildren])
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
               ("replacementStrings", replacements), ("info", obj(("version", 1), ("type", "CompleteDescription"))), ("tabs", tabs))
    return obj(("pageData", page)), rects


def build_qlinks():
    def qmap(cols):
        m = {}
        for c, params in enumerate(cols):
            for r, p in enumerate(params):
                m[13 + c - 4 * r] = P[p]
        return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))

    entries = [obj(("Tab", 1), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(COLUMNS))),
               obj(("Tab", 2), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(bent_spec.qlink_columns(bent_spec.SPEC))))]
    return obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", obj(("version", 4), ("map", entries))), ("Program Mode Q-Links", qmap(COLUMNS)))


# ------------------------------------------------------------------------------------------------------------------
def render_preview(bg, face, extra, assets, rects=(), demo=None, texts=None):
    norm = lambda p: float((demo or {}).get(p, DEMO.get(p, 0)))  # noqa: E731
    text = {**DEMO_TEXT, **(texts or {})}
    im = bg.convert("RGBA")
    for w in extra:
        if w["kind"] in ("film", "slide"):
            im.alpha_composite(stomp3d.frame(assets[w["strip"]], int(round(norm(w["param"]) * (w["frames"] - 1))), w["frames"]), tuple(w["box"][:2]))
    for w in face:
        if w["kind"] == "legend":
            on = int(round(norm(w["param"]) * (w["n"] - 1))) == w["idx"]
            im.alpha_composite(assets[w["img"] + ("_on.png" if on else "_off.png")], (w["x"], w["y"]))
        elif w["param"] != "Shift Free" or int(round(norm("Mode") * 2)) == 2:
            skin.preview(im, w, assets, norm, text.get(w["param"], ""), font(21), VALUE_COL)
    for w in extra:
        if w["kind"] == "cover" and int(round(norm("Mode") * 2)) == w["idx"]:
            im.alpha_composite(assets["key_shift_only.png"], tuple(w["box"][:2]))
    for q in rects:
        x, y, w_, h = map(int, q.split())
        ImageDraw.Draw(im).rounded_rectangle([x, y, x + w_, y + h], radius=10, outline=(255, 162, 26, 255), width=3)
    return im


def check_params(params_json):
    with open(params_json, encoding="utf-8") as f:
        params = json.load(f)["params"]
    names = [p["name"] for p in params]
    if names != PARAMS:
        sys.exit("make_skin: the plugin's parameters are %s, the skin expects %s" % (names, PARAMS))
    for p in params:
        if p["name"] in CHOICES and p.get("choices") and p["choices"] != CHOICES[p["name"]]:
            sys.exit("make_skin: choices of %s differ: %s" % (p["name"], p["choices"]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    ap.add_argument("--scene", help="only write the 3D scene for tools/stomp3d/bake.py into this folder")
    a = ap.parse_args()
    check_params(a.params)
    if a.scene:
        # the bake's legibility gate reads the choices as words (width, size, neighbours), not as pictures
        F.build([{k: v for k, v in w.items() if k != "draw_img"} for w in face_widgets()]).export(a.scene)
        return
    global CH
    CH = stomp3d.Chassis(CHASSIS)
    face = skin.place(CH, face_widgets())
    extra = extra_widgets(face)
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    line = dict(color=(246, 248, 246), edge=(2, 4, 4, 150), bar=True)
    pointers = {"case": dict(line, width=5.0, r0=0), "deck": dict(line, width=4.6, r0=0)}
    skin.save_parts(CH, face, save, pointers, FONT_SEMI)
    for w in extra:
        if "film" in w:
            save(w["strip"], w["film"])
    key = next(w for w in face if w["param"] == "Shift Free")
    st, _, _ = CH.text_on_key(skin.ident(key), ["SHIFT ONLY"], FONT_SEMI, [19], (150, 146, 142), (150, 146, 142))
    save("key_shift_only.png", skin._trim(stomp3d.frame(st, 0, 2), key))
    bg = CH.background()
    bg.convert("RGB").save(os.path.join(a.out, "bg_pedal.png"), optimize=True)
    bg_bent = bent_board.render_page(bent_spec.SPEC)
    bg_bent.save(os.path.join(a.out, "bg_bent.png"), optimize=True)
    for n, im in bent_board.make_assets(bent_spec.SPEC).items():
        save(n, im)

    tui, rects = build_tui(face, extra, dict(skin.defs([w for w in face if w["kind"] != "lever"], VALUE_COL, height=25.0)))
    for name, data in (("TUI.json", tui), ("Q-Links.json", build_qlinks())):
        with open(os.path.join(a.out, name), "w", encoding="utf-8", newline="\n") as f:
            f.write(dump_json(data) + "\n")

    if a.preview:
        if os.path.isdir(a.preview):
            shutil.rmtree(a.preview)
        os.makedirs(a.preview)
        bent = lambda: bent_board.page_with_widgets(bg_bent, bent_spec.SPEC, assets, bent_spec.DEMO)  # noqa: E731
        for name, im in (("PEDAL (clean)", render_preview(bg, face, extra, assets)), ("PEDAL (Q-Links)", render_preview(bg, face, extra, assets, rects)),
                         ("PEDAL (turned, bypassed)", render_preview(bg, face, extra, assets, (), DEMO2, DEMO2_TEXT)), ("BENT", bent())):
            im.convert("RGB").save(os.path.join(a.preview, "Mirrorz - %s.png" % name))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d files, %.1f KB" % (len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()
