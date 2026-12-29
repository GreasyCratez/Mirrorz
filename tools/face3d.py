"""Mirrorz's PEDAL page as a stomp3d scene, in flat page positions: a bronze pedal printed with a corridor of mirrors
in black, and its dark bronze deck on the butcher-block desk. make_skin.py --scene exports it, tools/stomp3d/bake.py
bakes tools/chassis/. Places and sizes follow the front view of the pedal it is a study of; the art and the words are
our own. MIT, (c) 2026 GreasyCratez.
"""
import math
import os
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "stomp3d"))
import stomp3d  # noqa: E402
import art      # noqa: E402
import gc_mark  # noqa: E402
import skin     # noqa: E402

SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
BOLD = os.path.join(HERE, "fonts", "TitilliumWeb-Bold.ttf")
CAPS = os.path.join(HERE, "fonts", "Montserrat-VF.ttf")

# ---- paint -------------------------------------------------------------------------------------------------------
BRONZE = (106, 77, 53)
INK = (15, 12, 11)
WHITE = (244, 242, 236)
PINK = (232, 44, 104)
PINK_D = (240, 82, 132)             # headings on the deck
DECK_C = (43, 33, 27)
RULE = (112, 84, 60)
GLASS = (10, 8, 8)
SILVER = (170, 160, 148)
PILL, PILL_INK = (236, 228, 216), (30, 18, 18)

# ---- the pedal: where the box and its controls sit on the page ------------------------------------------------------
PEDAL = (30, 38, 312, 576)
CASE_KNOB = 88
FACE_KNOBS = (("Mix", 93, 128), ("Amount", 277, 128), ("Voices", 92, 278), ("Animate", 278, 278))
LABEL_Y = {"Mix": 204, "Amount": 204, "Voices": 351, "Animate": 351}
TOGGLE = (186, 176)
MODE_Y = 241
MIRROR = (146, 262, 228, 352)       # the little mirror at the end of the corridor
TITLE_Y = 405
MARK = (186, 450, 104)
FOOT = (186, 532, 82)
LED = (278, 532)

# ---- the deck ----------------------------------------------------------------------------------------------------
DECK = (364, 14, 900, 600)
COLS = (478, 700, 922, 1144)
RULES = (589, 811, 1033)
ROWS = (215, 321, 427, 533)
HEAD_Y = 153
DECK_KNOB = 56
KX, VX = -53, 36
WIN_W, WIN_H = 96, 29
DIAL = (388, 34, 852, 92)
TRACE = (442, 1224)                 # x from and to of the two voices in the picture
CENTRE_Y = 80


def styles():
    black = dict(shape="skirted", skirt=(12, 12, 13), cap_color=(176, 176, 180), rough=.20, coat=.55, skirt_metal=0.0, cap_metal=1.0, cap_rough=.34,
                 spin=.80, conic=1, flutes=9)
    return {"case": dict(black, height=.40, disc=.60, depth=.24, flutes=8), "deck": dict(black, height=.30, disc=.60, depth=.20, flutes=8)}


def half_o_text(pr, xy, s, size, fill=WHITE, variation="Bold", width=None, track=1.0):
    """Wide capitals whose O is a mirror: a ring, one half of it filled. width: squeeze or stretch to this many px."""
    K = stomp3d.K
    f = ImageFont.truetype(CAPS, int(size * K))
    f.set_variation_by_name(variation)
    cap = f.getbbox("H")
    ch = cap[3] - cap[1]
    gap = track * K
    adv = [ch * 1.04 if c == "O" else f.getlength(c) for c in s]
    tot = sum(adv) + gap * (len(s) - 1)
    pad = int(8 * K)
    im = Image.new("L", (int(tot) + 2 * pad, int(ch) + 2 * pad), 0)
    d = ImageDraw.Draw(im)
    x, n = pad, 0
    for c, w in zip(s, adv):
        if c == "O":
            box = [x + w * .02, pad - ch * .015, x + w * .98, pad + ch * 1.015]
            d.ellipse(box, fill=255)
            t = ch * .19
            inner = [box[0] + t, box[1] + t, box[2] - t, box[3] - t]
            d.ellipse(inner, fill=0)
            d.pieslice(inner, *((90, 270) if n % 2 == 0 else (-90, 90)), fill=255)
            d.line([((box[0] + box[2]) / 2, inner[1]), ((box[0] + box[2]) / 2, inner[3])], fill=0, width=max(1, int(ch * .09)))
            n += 1
        else:
            d.text((x, pad - cap[1]), c, font=f, fill=255)
        x += w + gap
    if width:
        im = im.resize((int(im.width * width * K / tot), im.height), Image.LANCZOS)
    ink = Image.new("RGBA", im.size, tuple(fill) + (0,))
    ink.putalpha(im)
    w, h = (width or tot / K), ch / K
    pr.paste(ink, xy[0] - im.width / K / 2, xy[1] - im.height / K / 2)
    box = (xy[0] - w / 2, xy[1] - h / 2, xy[0] + w / 2, xy[1] + h / 2)
    pr.note(s, box, size, fill, wide=width is not None)
    return box


def _pedal(sc):
    pr, K = sc.print, stomp3d.K
    x0, y0, w, h = PEDAL
    box = (x0 + 3, y0 + 3, x0 + w - 3, y0 + h - 3)
    size = (int(box[2] * K), int(box[3] * K))
    vp = ((MIRROR[0] + MIRROR[2]) / 2, (MIRROR[1] + MIRROR[3]) / 2)

    # where the print stays off: round the words and the parts, softly
    words = [(x - 48, LABEL_Y[n] - 12, x + 48, LABEL_Y[n] + 12) for n, x, _ in FACE_KNOBS]
    words += [(TOGGLE[0] - 36, MODE_Y - 11, TOGGLE[0] + 36, MODE_Y + 11), (x0 + 12, TITLE_Y - 20, x0 + w - 12, TITLE_Y + 20),
              (MARK[0] - 56, MARK[1] - 20, MARK[0] + 56, MARK[1] + 20), (x0 + 20, y0 + 9, x0 + 76, y0 + 30), (x0 + w - 60, y0 + 9, x0 + w - 20, y0 + 30)]
    keep = Image.new("L", size, 255)
    d = ImageDraw.Draw(keep)
    for a, b, c, e in words:
        d.rounded_rectangle([v * K for v in (a - 1, b - 1, c + 1, e + 1)], radius=7 * K, fill=70)
    d.rectangle([v * K for v in MIRROR], fill=0)
    tx, ty = TOGGLE
    d.rounded_rectangle([v * K for v in (tx - 34, ty - 56, tx + 34, ty + 52)], radius=30 * K, fill=0)      # bare bronze round the toggle
    plate = ImageChops.multiply(art.corridor(box, K, vp), keep)
    clip = Image.new("L", size, 0)
    ImageDraw.Draw(clip).rounded_rectangle([v * K for v in box], radius=17 * K, fill=255)
    plate = ImageChops.multiply(plate, clip)
    ink = Image.new("RGBA", size, INK + (0,))
    ink.putalpha(plate)
    pr.im.alpha_composite(ink)

    hard = words + [(x - 26, y - 26, x + 26, y + 26) for _, x, y in FACE_KNOBS] + [MIRROR, (FOOT[0] - 50, FOOT[1] - 50, FOOT[0] + 50, FOOT[1] + 50),
                    (LED[0] - 20, LED[1] - 20, LED[0] + 20, LED[1] + 20), (TOGGLE[0] - 42, TOGGLE[1] - 62, TOGGLE[0] + 42, TOGGLE[1] + 56)]
    pink = Image.new("RGBA", size, PINK + (0,))
    pink.putalpha(ImageChops.multiply(art.dashes(box, K, hard), clip))
    pr.im.alpha_composite(pink)

    # the toggle's plate: a dark slot the lever travels in, so up, centre and down can be told apart
    pr.d.rounded_rectangle([tx - 22, ty - 48, tx + 22, ty + 44], radius=22, fill=SILVER + (255,))
    pr.d.rounded_rectangle([tx - 19, ty - 45, tx + 19, ty + 41], radius=19, fill=INK + (255,))

    # the mirror at the end of the corridor: a figure, a seam, and a reflection that leans its own way
    mx0, my0, mx1, my1 = MIRROR
    mw, mh = mx1 - mx0, my1 - my0
    pr.d.rounded_rectangle([mx0 - 1, my0 - 1, mx1 + 1, my1 + 1], radius=30, fill=INK + (255,))
    pr.d.rounded_rectangle([mx0 + 4, my0 + 4, mx1 - 4, my1 - 4], radius=26, fill=SILVER + (255,))
    with pr.layer(opacity=.55) as dl:
        dl.polygon([(mx0 + 12, my1 - 6), (mx0 + 30, my0 + 6), (mx0 + 38, my0 + 6), (mx0 + 20, my1 - 6)], fill=(230, 224, 214, 255))
    pr.d.line([(vp[0], my0 + 5), (vp[0], my1 - 5)], fill=INK + (255,), width=1.6)
    pr.d.line([(mx0 + 6, my1 - 14), (mx1 - 6, my1 - 14)], fill=INK + (255,), width=2)
    for side, lean, colour in ((-1, -.34, INK), (1, .40, (58, 40, 38))):
        fig = art.figure(34, 66, K, lean)
        g = Image.new("RGBA", fig.size, colour + (0,))
        g.putalpha(fig)
        pr.paste(g, vp[0] + side * 17 - 17, my1 - 14 - 66)

    for n, x, _ in FACE_KNOBS:
        half_o_text(pr, (x, LABEL_Y[n]), n.upper(), 19.5)
    half_o_text(pr, (TOGGLE[0], MODE_Y), "MODE", 19.5)
    pr.text((x0 + 46, y0 + 20), "OUT", SEMI, 18, WHITE)
    pr.text((x0 + w - 40, y0 + 20), "IN", SEMI, 18, WHITE)
    half_o_text(pr, (x0 + w / 2, TITLE_Y), "MIRRORZ", 40, variation="ExtraBold", width=270, track=2.0)
    pr.mark(gc_mark, *MARK, WHITE)
    for side in (-1, 1):                                       # pink either side of the mark, mirrored
        for i, (dx, hh) in enumerate(((68, 26), (80, 17), (92, 10))):
            x = MARK[0] + side * dx
            pr.d.rectangle([x - 2.6, MARK[1] - hh / 2, x + 2.6, MARK[1] + hh / 2], fill=PINK + (255,))


def trace_x(v):
    return TRACE[0] + (TRACE[1] - TRACE[0]) * v


def _deck(sc, widgets):
    pr = sc.print
    d = pr.d
    for x, t in zip(COLS, ("MIRROR", "MOVE", "OUT", "KEEP")):
        pr.text((x, HEAD_Y), t, BOLD, 20, PINK_D, track=2.8)
    for x in RULES:
        d.line([(x, HEAD_Y - 8), (x, 592)], fill=RULE, width=1.2)
    for c in widgets:
        if c.get("label"):
            pr.text(c["label_at"], c["label"], BOLD, 19, WHITE, track=.8)
    # one line in the middle, the mirror; the two voices leave it (they are live)
    x, y, w, h = DIAL
    d.rounded_rectangle([x, y, x + w, y + h], radius=9, fill=GLASS + (255,))
    d.line([(TRACE[0] - 6, CENTRE_Y), (TRACE[1], CENTRE_Y)], fill=(120, 110, 100), width=1.4)
    for i in range(13):
        u = trace_x(i / 12)
        d.line([(u, CENTRE_Y - 3.5), (u, CENTRE_Y + 3.5)], fill=(150, 136, 120), width=1.2)
    pr.text((415, CENTRE_Y - 22), "UP", SEMI, 18, WHITE, track=.8)
    pr.text((415, CENTRE_Y + 22), "DOWN", SEMI, 18, WHITE, track=.4)


def build(widgets):
    sc = stomp3d.Scene(
        slabs=[dict(id="pedal", rect=list(PEDAL), height=.92, radius=20, color=BRONZE, finish="flake", bevel=.07, collars=(123, 279)),
               dict(id="deck", rect=list(DECK), height=.40, radius=16, color=DECK_C, finish="powder", bevel=.07)],
        styles=styles(), camera=dict(zoom=.985, sy=-.010))
    _pedal(sc)
    _deck(sc, widgets)
    x, y, w, h = DIAL
    sc.screen(x + w / 2, y + h / 2, w, h, (128, 100, 74), bezel=5, height=.05, metal=.9, rough=.3, radius=9)
    skin.scene(sc, widgets, SEMI, window=GLASS, rim=(120, 92, 68), key=(40, 32, 30))
    for t in sc.j["toggles"]:
        t["vert"] = True                  # down = Detune, middle = Flutter, up = Shift
    return sc
