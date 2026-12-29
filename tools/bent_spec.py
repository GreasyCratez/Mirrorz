"""bent_spec.py - Mirrorz's BENT page: what goes on the board (drawn by tools/bent_board.py, the family's shared board;
this file only says what is on this plugin's board).

The board is the shifter's workings: one memory chip is the short delay line, a ramp generator sweeps the two reading
heads over it, a crystal clocks it and a detector listens to the playing. The bends:
  BLIND   the second head's lead lifted          -> a hole every time the ramp jumps
  STUCK   a sticky switch in the ramp            -> the pitch snaps to unison and jumps back
  CRACK   one mirror cracked                     -> the lower voice is quieter and answers crooked
  STARVE  the crystal starved                    -> grainy steps, and loud notes sag
  FLIP    the detector wired backwards           -> quiet bends, loud holds still
  LOOP    a wire from the output to the input    -> reflections of reflections (bounded)
  BITS    FULL / 8 / 5: data lines cut
  BEND    the toggle that switches all of it in (down = the stock pedal)
Bronze-black solder mask with hot-pink print, a cat in a hall of mirrors in the copper, REV GC-183.

Q-Links in COLUMNS (the house direction): the shared bent_board.py draws two rows of four panels, so this file registers
a two-column layout at run time (as other plugins of the family do); bent_board.py stays byte-identical.
"""
import math

from PIL import Image, ImageDraw

import bent_board as bb

bb.MASKS["bronzeblack"] = dict(sub=(14, 10, 8), pour=(46, 33, 23), hi=(64, 46, 32), hi2=(96, 70, 48), hatch=(104, 74, 50),
                               panel=(19, 13, 11), line=(244, 130, 176), dim=(238, 150, 186), edge=(9, 6, 4), bevel=(112, 82, 56))

# ---- the cat in the hall of mirrors --------------------------------------------------------------------------------
_mascot = bb.mascot_mask


def _cat(d, at, s, turn, width):
    """A sitting cat seen from the front, its tail curled to one side (turn = -1 / 1)."""
    poly = lambda pts, fill=255: d.polygon([at(turn * x, y) for x, y in pts], fill=fill)  # noqa: E731
    oval = lambda cx, cy, rx, ry, fill=255: d.ellipse([min(at(turn * (cx - rx), cy - ry)[0], at(turn * (cx + rx), cy - ry)[0]), at(0, cy - ry)[1],  # noqa: E731
                                                       max(at(turn * (cx - rx), cy)[0], at(turn * (cx + rx), cy)[0]), at(0, cy + ry)[1]], fill=fill)
    poly([(-20, 58), (-23, 30), (-13, 2), (13, 2), (23, 30), (20, 58)])                       # body
    oval(-13, 50, 12, 11)
    oval(13, 50, 12, 11)
    oval(0, -13, 21, 18)                                                                      # head
    poly([(-20, -17), (-18, -43), (-4, -28)])
    poly([(20, -17), (18, -43), (4, -28)])
    for ex in (-8, 8):
        oval(ex, -14, 4.6, 3.6, 0)
        oval(ex, -14, 1.2, 3.4)
    poly([(-2.6, -6), (2.6, -6), (0, -2.5)], 0)
    for k in (-1, 1):
        for dy in (-3, 2):
            d.line([at(turn * k * 8, -3 + dy * .4), at(turn * k * 31, -5 + dy * 2.2)], fill=255, width=width)
    d.line([at(0, 22), at(0, 56)], fill=0, width=width)                                       # the line between the front legs
    tail = [at(turn * x, y) for x, y in bb.bezier((18, 56), (48, 62), (48, 20), (31, 22), 24)]
    d.line(tail, fill=255, width=width * 5, joint="curve")


def _mascot_mask(kind, x, y, s=1.0):
    if kind != "mirrorcat":
        return _mascot(kind, x, y, s)
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    cx, cy = x + 75 * s, y + 70 * s
    for i, q in enumerate((1.0, .80, .64)):                       # frames inside frames
        w, h, lean = 128 * s * q, 104 * s * q, math.radians((-3, 2.5, -2)[i])
        pts = [(cx + a * math.cos(lean) - b * math.sin(lean), cy + a * math.sin(lean) + b * math.cos(lean)) for a, b in ((-w, -h), (w, -h), (w, h), (-w, h))]
        d.line([(bb.P(a), bb.P(b)) for a, b in pts + pts[:2]], fill=255, width=int(bb.P((4.5 - i * 1.2) * s)), joint="curve")
    main = lambda px, py: (bb.P(cx + px * s * 1.05), bb.P(cy + py * s * 1.05))  # noqa: E731
    _cat(d, main, s, 1, int(bb.P(1.5 * s)))
    for side in (-1, 1):                                          # its reflections, turned away from each other
        at = lambda px, py, side=side: (bb.P(cx + side * 88 * s + px * s * .62), bb.P(cy + 14 * s + py * s * .62))  # noqa: E731
        _cat(d, at, s, side, max(1, int(bb.P(1.0 * s))))
        d.line([(bb.P(cx + side * 54 * s), bb.P(cy - 56 * s)), (bb.P(cx + side * 54 * s), bb.P(cy + 62 * s))], fill=255, width=int(bb.P(2 * s)))
    return m, [], []


bb.mascot_mask = _mascot_mask

# ---- the two-column layout -----------------------------------------------------------------------------------------
COL_X = (40, 962)                 # left / right column of panels
ROW_Y = (44, 186, 328, 470)       # the four panels of a column, top to bottom


def _slot_box(row, col):
    """row 0 = the left column (spec "top"), row 1 = the right column (spec "bottom"); col = place, top to bottom."""
    return COL_X[row], ROW_Y[col], bb.SLOT_W, bb.SLOT_H


def _qlink_rects():
    return ["%d %d %d %d" % (x - 6, ROW_Y[0] - 6, bb.SLOT_W + 12, ROW_Y[3] + bb.SLOT_H - ROW_Y[0] + 12) for x in COL_X]


_layout = bb.control_layout


def _control_layout(ctl, row, col):
    out = _layout(ctl, row, col)
    for wd in out:
        if wd["kind"] == "bseg":                                  # the shared board's 40 px segments: finger size
            wd.update(y=wd["y"] - 4, h=48)
    return out


bb.control_layout = _control_layout
bb.slot_box = _slot_box
bb.qlink_rects = _qlink_rects
bb.SLOT_X = list(COL_X)


def qlink_columns(spec):
    """The two Q-Link banks as columns, top to bottom (parameter names)."""
    return [[c["param"] for c in spec["top"]], [c["param"] for c in spec["bottom"]]]


LPAD = bb.SLOT_W + 14
RPAD = -14


def lpad(k):
    return (COL_X[0] + LPAD, ROW_Y[k] + bb.SLOT_H + 14)


def rpad(k):
    return (COL_X[1] + RPAD, ROW_Y[k] - 14)


# ---- the parts -----------------------------------------------------------------------------------------------------
RAM, RAMP, ENV = (500, 470), (500, 130), (792, 130)


def parts(d, lyr):
    _ = lyr
    bb.dip(d, RAMP[0], RAMP[1], 8, 100, 34, ("RAMP", "x 2 HEADS"), socket=False, print_size=13)
    bb.dip(d, ENV[0], ENV[1], 8, 100, 34, ("DETECT", "ENV"), socket=False, print_size=13)
    bb.dip(d, RAM[0], RAM[1], 16, 132, 36, ("DELAY LINE", "2048"), socket=False, print_size=13)
    bb.crystal(d, 788, 470, "32.768")                                              # Starve
    bb.trimpot(d, 442, 222, 26, 40)                                                # Blind: the second head
    bb.ceramic(d, 846, 222, 13, "22n")                                             # Flip
    bb.glass_diode(d, 446, 372, (206, 110, 44), (30, 30, 30))                      # Crack
    bb.film_box(d, 838, 394, 54, 26, "FB")                                         # Loop


SPEC = dict(
    mask="bronzeblack",
    title="MIRRORZ",
    rev="REV GC-183",
    mascot=("mirrorcat", 565, 222, 0.98),
    seed=183,
    top=[
        dict(kind="knob", param="Blind", name="Blind", pad_dx=LPAD, to=(446, 130),
             path=[lpad(0), (364, lpad(0)[1]), (404, 130), (446, 130)]),
        dict(kind="knob", param="Stuck", name="Stuck", pad_dx=LPAD, to=(442, 222),
             path=[lpad(1), (364, lpad(1)[1]), (384, lpad(1)[1] - 20), (384, 238), (400, 222), (442, 222)]),
        dict(kind="knob", param="Crack", name="Crack", pad_dx=LPAD, to=(429, 372),
             path=[lpad(2), (366, lpad(2)[1]), (398, 372), (429, 372)]),
        dict(kind="knob", param="Starve", name="Starve", pad_dx=LPAD, to=(788, 484),
             path=[lpad(3), (362, lpad(3)[1]), (394, 546), (760, 546), (788, 518), (788, 484)]),
    ],
    bottom=[
        dict(kind="knob", param="Flip", name="Flip", pad_dx=RPAD, to=(846, 222),
             path=[rpad(0), (922, rpad(0)[1]), (906, rpad(0)[1] + 16), (906, 206), (890, 222), (846, 222)]),
        dict(kind="knob", param="Loop", name="Loop", pad_dx=RPAD, to=(868, 394),
             path=[rpad(1), (928, rpad(1)[1]), (900, 200), (900, 366), (872, 394), (868, 394)]),
        dict(kind="seg", param="Bits", name="Bits", options=["Full", "8", "5"]),
        dict(kind="toggle", param="Bend", name="BEND"),
    ],
    traces=[
        [(552, 130), (620, 130), (648, 158)],
        [(742, 130), (690, 130), (662, 158)],
        [(500, 450), (500, 420), (464, 384)],
        [(568, 470), (762, 470)],
        [(500, 150), (500, 180), (458, 222)],
        [(810, 394), (780, 394), (760, 414), (568, 450)],
    ],
    vias=[(648, 158), (662, 158)],
    parts=parts,
    tape=[],
    wires=[((866, 394), (760, 590), (520, 600), (446, 480), (236, 100, 170))],
    leads=[],
    glue=[],
    kapton=[],
    sticker=(652, 62, 5),
    notes=[
        (398, 62, "lead lifted", 18, -4),
        (404, 250, "sticks", 19, -3),
        (388, 330, "cracked", 19, -3),
        (560, 508, "starve the clock", 18, -2),
        (846, 64, "backwards", 17, -3),
        (792, 340, "hall of halls", 17, -3),
    ],
    arrows=[],
    skulls=[(724, 506, 11)],
    stars=[(560, 52), (930, 572)],
    tag=(866, 516),
    legend=(560, 562),
)

PRODUCT = "Mirrorz"
TABS = ["PEDAL", "BENT"]
ACTIVE = 1
DEMO = {"Blind": (0.35, "35 %"), "Stuck": (0.2, "20 %"), "Crack": (0.6, "60 %"), "Starve": (0.0, "0 %"),
        "Flip": (0.4, "40 %"), "Loop": (0.45, "45 %"), "Bits": (1, ""), "Bend": (1, "")}
