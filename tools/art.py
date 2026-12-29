"""art.py - the print on Mirrorz, drawn from code: a corridor of mirrors that repeats inward, torn black ink on
bronze, a few upright hot-pink dashes, and at the end of the corridor a figure whose reflection leans the other way.
Everything is in flat page pixels; fixed seeds, so every build draws the same picture. MIT, (c) 2026 GreasyCratez."""
import math
import random

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter


def noise(w, h, cell, seed, octaves=4):
    """Smooth value noise 0..1."""
    rng, out, amp, tot = np.random.default_rng(seed), np.zeros((h, w), "float32"), 1.0, 0.0
    for o in range(octaves):
        c = max(2, cell / 2 ** o)
        g = rng.random((int(h / c) + 3, int(w / c) + 3)).astype("float32")
        im = Image.fromarray(g).resize((int(g.shape[1] * c), int(g.shape[0] * c)), Image.BICUBIC)
        out += amp * np.asarray(im)[:h, :w]
        tot += amp
        amp *= .5
    return out / tot


def corridor(box, k, vp, seed=7):
    """The black plate, an "L" mask K x the page: frame inside frame toward vp, every other one leaning."""
    x0, y0, x1, y1 = box
    W, H = int(x1 * k), int(y1 * k)
    r = random.Random(seed)
    m = Image.new("L", (W, H), 0)
    d = ImageDraw.Draw(m)

    def frame(s, turn):
        cx, cy = vp
        pts = [(x0 - 4, y0 - 4), (x1 + 4, y0 - 4), (x1 + 4, y1 + 4), (x0 - 4, y1 + 4)]
        ca, sa = math.cos(turn), math.sin(turn)
        out = []
        for px, py in pts:
            dx, dy = (px - cx) * s, (py - cy) * s
            out.append((cx + dx * ca - dy * sa, cy + dx * sa + dy * ca))
        return out

    def rough_line(a, b, w):
        n = max(2, int(math.hypot(b[0] - a[0], b[1] - a[1]) / 9))
        pts = [(a[0] + (b[0] - a[0]) * i / n + r.gauss(0, w * .12), a[1] + (b[1] - a[1]) * i / n + r.gauss(0, w * .12)) for i in range(n + 1)]
        for p, q in zip(pts, pts[1:]):
            ww = max(1, int(w * r.uniform(.6, 1.35) * k))
            d.line([(p[0] * k, p[1] * k), (q[0] * k, q[1] * k)], fill=255, width=ww)
            d.ellipse([q[0] * k - ww / 2, q[1] * k - ww / 2, q[0] * k + ww / 2, q[1] * k + ww / 2], fill=255)

    scales = [.93, .735, .575, .45, .355, .28, .222]
    turns = [math.radians(2.6 if i % 2 else -2.6) * (1 if i else .3) for i in range(len(scales))]
    # the walls between the frames: torn ink in every other band
    bands = Image.new("L", (W, H), 0)
    bd = ImageDraw.Draw(bands)
    for i, (s, turn) in enumerate(zip(scales, turns)):
        bd.polygon([(x * k, y * k) for x, y in frame(s, turn)], fill=255 if i % 2 == 0 else 20)
    b = np.asarray(bands, "float32") / 255
    n1 = noise(W, H, 34 * k, seed + 1, 5)
    n2 = noise(W, H, 8 * k, seed + 2, 3)
    a = np.clip((b * .70 + (n1 - .5) * 1.8 + (n2 - .5) * 1.6 - .19) * 9, 0, 1)
    out = Image.fromarray((a * 255).astype("uint8"))
    # each frame: a strip of bare bronze with a heavy black line inside it, so the corridor reads through the ink
    gap = Image.new("L", (W, H), 0)
    gd = ImageDraw.Draw(gap)
    for i, (s, turn) in enumerate(zip(scales, turns)):
        f = frame(s, turn)
        gd.line([(x * k, y * k) for x, y in f + f[:2]], fill=255, width=int((3 + 10 * s) * k), joint="curve")
    out = ImageChops.subtract(out, gap)
    for i, (s, turn) in enumerate(zip(scales, turns)):
        f = frame(s, turn)
        for j in range(4):
            rough_line(f[j], f[(j + 1) % 4], 1.4 + 6.0 * s)
    # where the floor, ceiling and walls meet
    for p in frame(1.0, 0):
        rough_line(p, (vp[0] + (p[0] - vp[0]) * .2, vp[1] + (p[1] - vp[1]) * .2), 4.5)
    a = np.maximum(np.asarray(out, "float32"), np.asarray(m, "float32")) / 255
    a = np.clip(a - np.clip((noise(W, H, 4 * k, seed + 3, 3) - .67) * 5, 0, 1), 0, 1)      # worn through to the bronze
    out = Image.fromarray((a * 255).astype("uint8"))
    d = ImageDraw.Draw(out)
    for _ in range(520):
        x, y = r.uniform(x0, x1), r.uniform(y0, y1)
        s = r.expovariate(1 / .9) + .3
        d.ellipse([(x - s) * k, (y - s * r.uniform(.6, 1.8)) * k, (x + s) * k, (y + s) * k], fill=255)
    for _ in range(46):
        x, y = r.uniform(x0, x1), r.uniform(y0, y1)
        ang, ln = r.gauss(-1.1, .35), r.uniform(10, 46)
        d.line([(x * k, y * k), ((x + ln * math.cos(ang)) * k, (y + ln * math.sin(ang)) * k)], fill=255, width=max(1, int(r.uniform(.5, 1.3) * k)))
    return out


def dashes(box, k, avoid, seed=19):
    """Upright hot-pink dashes, sparse. avoid: boxes (x0, y0, x1, y1) they keep clear of. An "L" mask."""
    x0, y0, x1, y1 = box
    r = random.Random(seed)
    m = Image.new("L", (int(x1 * k), int(y1 * k)), 0)
    d = ImageDraw.Draw(m)
    spots = []
    cols = 11
    mid = y0 + (y1 - y0) * .55
    for half, (lo, hi, want) in enumerate(((y0 + 34, mid, 14), (mid, y1 - 40, 11))):
        got = 0
        for i in range(2500):
            if got >= want:
                break
            x = x0 + 8 + (x1 - x0 - 16) * (r.randrange(cols) + .5) / cols + r.gauss(0, 2)
            h = r.uniform(20, 36)
            y = r.uniform(lo, hi - h * .5)
            if any(a - 4 < x < c + 4 and b - h - 2 < y < e + 2 for a, b, c, e in avoid) or any(abs(x - u) < 24 and abs(y - v) < 42 for u, v in spots):
                continue
            spots.append((x, y))
            got += 1
            w = r.choice((4.8, 5.8, 6.6))
            d.rectangle([(x - w / 2) * k, y * k, (x + w / 2) * k, (y + h) * k], fill=255)
    worn = noise(m.width, m.height, 3 * k, seed, 3)
    a = np.asarray(m, "float32") / 255 * np.clip((.74 - worn) * 8, 0, 1)
    return Image.fromarray((a * 255).astype("uint8"))


def figure(w, h, k, lean):
    """A standing figure in a long coat as an "L" mask of w x h flat px, leaning by `lean` radians at the head."""
    im = Image.new("L", (int(w * k), int(h * k)), 0)
    d = ImageDraw.Draw(im)
    s = h / 80.0

    def p(x, y):                                  # x from the middle, y from the floor up (figure units)
        bend = math.tan(lean) * (y ** 1.35) / (78 ** .35)
        return ((w / 2 + (x + bend) * s) * k, (h - y * s) * k)
    d.polygon([p(-9, 0), p(-4.5, 0), p(-1, 26), p(-4, 27)], fill=255)
    d.polygon([p(3, 0), p(7.5, 0), p(4, 27), p(0, 26)], fill=255)
    d.polygon([p(-9.5, 20), p(-4, 24), p(5, 23), p(8, 20), p(7, 40), p(9.5, 52), p(7, 57), p(2.5, 59), p(-2.5, 59), p(-7.5, 56), p(-9.5, 50), p(-6.5, 39)], fill=255)
    d.line([p(-8, 52), p(-13, 39), p(-11.5, 28)], fill=255, width=int(3.6 * s * k), joint="curve")
    d.line([p(8, 52), p(11, 40), p(9, 29)], fill=255, width=int(3.6 * s * k), joint="curve")
    d.polygon([p(-2.4, 57), p(2.4, 57), p(2.4, 62), p(-2.4, 62)], fill=255)
    cx, cy = p(0, 68)
    d.ellipse([cx - 6.6 * s * k, cy - 7.8 * s * k, cx + 6.6 * s * k, cy + 7.8 * s * k], fill=255)
    return im
