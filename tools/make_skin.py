#!/usr/bin/env python3
"""make_skin.py draws the Changeling artwork and writes the MPC skin: two solid filter curves on warm white.

    python plugins/Changeling/tools/make_skin.py [--out DIR]

Needs Windows, Pillow and Microsoft Edge (Edge renders the SVG drawings without a window).

Reads   build/params.json                       (tools/build.py writes it; build first)
        tools/fonts/BarlowSemiCondensed-*.ttf   (SIL OFL, license beside them)
Writes  skins/TUI.json, skins/Q-Links.json and every PNG they use
        build/preview/mock_paper_<page>_<state>.png
        With --out DIR: DIR/skins and DIR/preview instead.

tools/build.py copies skins/ into the plugin folder as "Plugin Skins/".

LOOK
  Flat: paper #f3eee4, ink #16161c, channel 1 blue #2747f5, channel 2 orange #ff5a36.
  Each channel is one solid shape: its filter's response curve.

CURVES
  On a log frequency axis resonance sets the curve's shape and cutoff slides it sideways.
  Three pictures make one curve. All three follow Filter Pos n: 0..1 spans 26.7 Hz to 20 kHz and the screen's 1280 px.
    head   the peak and the slope, HL px left of the cutoff to HR px right of it; one per resonance step
    band   the strip from this step's low-end level down to the lowest low-end level; one per resonance step
    base   the block below that; one for all steps
  IndexedEnabling/<i>/<N>/<Reso handle> shows the pictures of resonance step i.
  Each picture is the puck of an XYPad exactly one puck high, so it moves sideways only. A pad moves its puck's
  center across its box less half a puck at each end, so a box 1280 px wider than the puck gives 1280 px of travel.
  The boxes extend past both screen edges.
  A transparent picture covers the curve area and takes its touches (SHIELD).
  The shapes have ALPHA opacity. Over paper they show the channel colors; the front shape darkens over the back one.
  With ALPHA below 1 the pieces of a shape meet edge to edge. With ALPHA = 1 they overlap by 24 px.
  With Stereo Link on, channel 2's curve uses channel 1's Reso, and the back curve shows only on LFO Link Invert.
  The dB scale is linear up to +12 dB and compressed above. The peak stops growing where the filter starts to whistle.

PAGES (rows of four Q-Links, Bank Direction "RowTopDown")
  CH 1, CH 2   Cutoff, Reso, Env Sweep, Sens | Attack, Release, LFO Rate, LFO Depth | Env Mode, VCA, LFO Wave, LFO To |
               Tempo Sync. The large number in the header shows the channel's Cutoff. LINK at the top right switches Stereo Link.
  MASTER       Drive, Mix, Output | Beat 1, Beat 2 | Stereo Link, Tempo Sync, LFO Link
  The page's own channel is the front curve (channel 1 on MASTER). The header bars follow Env Level 1 and 2.

STATES
  states_of() holds the rules. An idle control turns gray, its label says why, and it still works.

FONTS
  Barlow Semi Condensed for baked labels, the MPC's Titillium Web for live values. The skin ships pictures only.
"""

import argparse
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
SDK = os.path.dirname(os.path.dirname(PROJECT))
sys.path.insert(0, os.path.join(SDK, "tools"))
import gen_ui as G  # noqa: E402  (the SDK's generator: reused for its JSON building blocks)

SKINS = os.path.join(PROJECT, "skins")
PREVIEW = os.path.join(PROJECT, "build", "preview")
PARAMS = os.path.join(PROJECT, "build", "params.json")
FONTS = os.path.join(HERE, "fonts")

# --------------------------------------------------------------------------------------------
# Geometry (the MPC's tab area is 1280 x 628) and colors
# --------------------------------------------------------------------------------------------
W, H = 1280, 628
PAPER, INK, BLUE, ORANGE = "#f3eee4", "#16161c", "#2747f5", "#ff5a36"
TRACK, PILL = "#d5cdbd", "#e4dccc"
LAB = "#45433f"                      # labels
DIMTXT = "#6e6a62"                   # dimmed text on paper (4.7 : 1)
DIMPILL = "#5d5a55"                  # dimmed text on a pill (5.0 : 1)
DIMFILL = "#8f897d"                  # a dimmed knob (3.0 : 1 on paper)
DIMSEL = "#6e6a62"                   # a dimmed selected segment (paper text on it: 4.7 : 1)
ACCENT = [BLUE, ORANGE, INK]         # per page
PAGE_NAMES = ["CH 1", "CH 2", "MASTER"]
PAGE_TAG = ["ch1", "ch2", "master"]

HEAD_H = 78                          # the header's height
CURVE_BOT = 318                      # the curves stand on this line; the controls are below it
# the curves
F_LO, F_HI = 26.7, 20000.0           # Filter Pos 0 and 1 (changeling_dsp.h: kFcMin, kFcMax)
K_MAX, K_WHISTLE = 2.263, 1.976      # feedback at Reso 10; feedback where the filter starts to whistle
OCT_PX = W / math.log2(F_HI / F_LO)  # 134 px an octave
Y_0DB, PX_DB = 168, 3.4              # where 0 dB is, and the scale
SOFT_FROM, SOFT_SPAN = 12.0, 11.0    # the scale compresses above +12 dB, so the tallest peak (38 dB) fits
N_RESO = 16
HL, HR = 228, 288                    # a head's reach left and right of the cutoff
BLEND = 180                          # px at a head's left end over which it settles on the low-end level
ALPHA = 0.82                         # opacity of the shapes
SEAM = 0 if ALPHA < 1 else 24        # overlap of block and head (opaque shapes only)
SHIELD = True
KNOB_FRAMES, ARC_FRAMES, ENV_FRAMES = 65, 33, 17
DISC, ARC_W, ARC_H = 86, 108, 92
BIG = (628, 8, 290, 66)              # the large number, in the header
ENV_BAR = [(392, 22, 180, 14), (392, 50, 180, 14)]
MARK = (936, 18, 150, 52)
LINKBTN = (1098, 18, 142, 52)
NOTE = (612, 18, 316, 52)            # CH 2: "CONTROLS FOLLOW CHANNEL 1"


def argb(hexrgb, a=255):
    return "%02x%s" % (a, hexrgb.lstrip("#"))


def rgb(hexrgb):
    return tuple(int(hexrgb[i:i + 2], 16) for i in (1, 3, 5))


# --------------------------------------------------------------------------------------------
# The curve pictures (Pillow, 4 x oversampled: exact edges, so the pieces meet without a seam)
# --------------------------------------------------------------------------------------------
def response_db(ratio, k):
    """The four-pole low-pass with feedback k, at ratio = f / cutoff."""
    s = 1j * ratio / .834
    h = 1 / ((s * s * 2.02 + s * 2.02 * 1.421) / 2.02 + 1)
    s /= 2.05
    h *= 1 / (s * s + s / 1.265 + 1)
    return 20 * math.log10(max(1e-9, abs(h / (1 + k * h))))


def shown_db(d):
    return d if d <= SOFT_FROM else SOFT_FROM + SOFT_SPAN * (1 - math.exp(-(d - SOFT_FROM) / SOFT_SPAN))


def reso_k(i):
    return min(K_MAX * i / (N_RESO - 1.0), K_WHISTLE * 0.999)


def level_y(i):
    """The row of step i's low-end level (a whole pixel)."""
    return int(round(Y_0DB + PX_DB * 20 * math.log10(1 + reso_k(i))))


Y_BASE = level_y(N_RESO - 1)         # the lowest low-end level: the base block's top
BLOCK_W = W - HL + SEAM


def curve_y(i, x):
    """Screen row of step i's curve x px right of the cutoff."""
    k, yl = reso_k(i), level_y(i)
    y = Y_0DB - PX_DB * shown_db(response_db(2 ** (x / OCT_PX), k))
    y += yl - (Y_0DB + PX_DB * 20 * math.log10(1 + k))            # the low end lands on its whole pixel
    t = max(0.0, min(1.0, (x + HL) / float(BLEND)))
    return min(CURVE_BOT, yl + t * t * (3 - 2 * t) * (y - yl))


def head_top(i):
    return max(HEAD_H, int(math.floor(min(curve_y(i, -HL + j * .5) for j in range(2 * (HL + HR) + 1)))) - 1)


def shape_color(hexrgb):
    """The color that, at ALPHA over paper, gives hexrgb."""
    return tuple(max(0, min(255, int(round((c - (1 - ALPHA) * p) / ALPHA)))) for c, p in zip(rgb(hexrgb), rgb(PAPER)))


def over_paper(hexrgb):
    """A shape's color as it shows over paper (the channel color, to within rounding)."""
    return "#%02x%02x%02x" % tuple(int(round(ALPHA * c + (1 - ALPHA) * p)) for c, p in zip(shape_color(hexrgb), rgb(PAPER)))


def solid(mask, hexrgb):
    r, g, b = shape_color(hexrgb)
    im = Image.new("RGBA", mask.size, (r, g, b, 0))
    im.putalpha(mask.point(lambda v: int(round(v * ALPHA))))
    return im


def head_image(i, hexrgb):
    top, S = head_top(i), 4
    w, h = HL + HR, CURVE_BOT - top
    pts = [(j, (curve_y(i, -HL + j / float(S)) - top) * S) for j in range(w * S + 1)] + [(w * S, h * S), (0, h * S)]
    big = Image.new("L", (w * S, h * S), 0)
    ImageDraw.Draw(big).polygon(pts, fill=255)
    return solid(big.resize((w, h), Image.BOX), hexrgb)


def block_image(height, hexrgb):
    return solid(Image.new("L", (BLOCK_W, height), 255), hexrgb)


def head_box(i):
    """The XYPad box that puts step i's head HL px left of the cutoff at every Filter Pos."""
    top = head_top(i)
    return (-HL, top, W + HL + HR, CURVE_BOT - top)


def band_box(i):
    return (-HL - BLOCK_W + SEAM, level_y(i), W + BLOCK_W, Y_BASE - level_y(i))


BASE_BOX = (-HL - BLOCK_W + SEAM, Y_BASE, W + BLOCK_W, CURVE_BOT - Y_BASE)


def pad_left(box, puck_w, v):
    """The left edge of an XYPad's puck at position v."""
    return box[0] + v * (box[2] - puck_w)


# --------------------------------------------------------------------------------------------
# SVG pieces
# --------------------------------------------------------------------------------------------
def pt(cx, cy, r, a):
    a = math.radians(a - 90)
    return cx + r * math.cos(a), cy + r * math.sin(a)


def arc(cx, cy, r, a, b, col, w):
    a, b = min(a, b), max(a, b)
    if b - a < 0.01:
        return ""
    x, y = pt(cx, cy, r, a)
    X, Y = pt(cx, cy, r, b)
    return f'<path d="M{x:.2f} {y:.2f}A{r} {r} 0 {int(b - a > 180)} 1 {X:.2f} {Y:.2f}" fill="none" stroke="{col}" stroke-width="{w}" stroke-linecap="round"/>'


def T(x, y, s, size, col, w=600, a="start", ls=0):
    return f'<text x="{x}" y="{y}" font-size="{size}" fill="{col}" font-weight="{w}" text-anchor="{a}" letter-spacing="{ls}">{s}</text>'


def R(x, y, w, h, r, fill, st="none", sw=1):
    return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{fill}" stroke="{st}" stroke-width="{sw}"/>'


WAVE = ["M-14 6L-5 -8L5 8L14 -6", "M-14 8V-8H0V8H14V-8", "M-14 8L0 -8V8L14 -8V8", "M-14 8V-8L0 8V-8L14 8"]


# --------------------------------------------------------------------------------------------
# Controls
# --------------------------------------------------------------------------------------------
LINK, SYNC, LFOLINK = "Stereo Link", "Tempo Sync", "LFO Link"
METERS = ["Filter Pos 1", "Filter Pos 2", "Env Level 1", "Env Level 2"]
BIPOLAR = {"Env Sweep 1", "Env Sweep 2"}
KNOBS = [("Cutoff", "CUTOFF"), ("Reso", "RESONANCE"), ("Env Sweep", "SWEEP"), ("Sens", "SENS"),
         ("Attack", "ATTACK"), ("Release", "RELEASE"), ("LFO Rate", "LFO RATE"), ("LFO Depth", "LFO DEPTH")]
PILLS = [("Env Mode", "ENVELOPE", ["ENV", "GATE"], 40, 176), ("VCA", "VCA", ["OFF", "ON"], 240, 152),
         ("LFO Wave", "LFO WAVE", [0, 1, 2, 3], 416, 300), ("LFO To", "LFO TO", ["VCA", "BOTH", "VCF"], 740, 270)]
SYNC_PILL = ("TEMPO SYNC", ["OFF", "ON"], 178)
KNOB_Y, KNOB_H, PILL_Y, PILL_H = 332, 174, 523, 96
PILL_PAD, LABEL_Y, SEG_Y = 8, 26, 38   # in a pill's cell: space at each side, the label's baseline, the pill's top
QTAG = 38                            # the MPC's Q tag: a square in a Q-Link rectangle's top left corner
TAG_GAP = {"knob": (30, 40), "pill": (32, 32)}   # from a left and a right group's rectangle to its first cell: the tag's place
GROUP_Y = {"knob": 319, "pill": 509}             # the rectangles' top edges
CELL_W = 146


def base(name):
    return name[:-2] if name[-2:] in (" 1", " 2") else name


def tag_of(name):
    return base(name).lower().replace(" ", "")


def controls(pi):
    """Every control of a page: dict(name, kind, box, label, group, slot, ...). group/slot: its Q-Link place."""
    out = []
    knob = lambda name, label, x, g, s, w=CELL_W: dict(name=name, kind="knob", box=(x - 10, KNOB_Y, w, KNOB_H), label=label, group=g, slot=s)
    pill = lambda name, label, segs, x, w, g, s: dict(name=name, kind="pill", box=(x - PILL_PAD, PILL_Y, w + 2 * PILL_PAD, PILL_H), label=label, segs=segs, group=g, slot=s)
    if pi < 2:
        n = " %d" % (pi + 1)
        out.append(dict(name=LINK, kind="linkbtn", box=LINKBTN, label="LINK", group=None, slot=None))
        for i, (pn, lab) in enumerate(KNOBS):
            out.append(knob(pn + n, lab, 40 + 152 * i, i // 4, i % 4, 108 if i == 3 else CELL_W))
        for i, (pn, lab, segs, x, w) in enumerate(PILLS):
            out.append(pill(pn + n, lab, segs, x, w, 2, i))
        out.append(pill(SYNC, SYNC_PILL[0], SYNC_PILL[1], 1062, SYNC_PILL[2], 3, 0))
        return out
    for i, (name, lab) in enumerate((("Drive", "DRIVE"), ("Mix", "MIX"), ("Output", "OUTPUT"))):
        out.append(knob(name, lab, 40 + 152 * i, 0, i))
    for i in range(2):
        out.append(knob("Beat %d" % (i + 1), "BEAT %d" % (i + 1), 648 + 190 * i, 1, i, 184))
    out.append(pill(LINK, "STEREO LINK", ["OFF", "ON"], 40, 178, 2, 0))
    out.append(pill(SYNC, SYNC_PILL[0], SYNC_PILL[1], 242, SYNC_PILL[2], 2, 1))
    out.append(pill(LFOLINK, "LFO LINK", ["OFF", "NORMAL", "INVERT"], 444, 330, 2, 2))
    return out


def seg_boxes(ctl):
    """The segments of a pill, in the pill's cell: whole pixels that fill the pill's width."""
    w, n = ctl["box"][2] - 2 * PILL_PAD, len(ctl["segs"])
    xs = [int(round(w * j / float(n))) for j in range(n + 1)]
    return [(PILL_PAD + xs[j], SEG_Y, xs[j + 1] - xs[j], 54) for j in range(n)]


def group_rect(pi, g):
    """A group's Q-Link rectangle: its cells, with room for the Q tag at the left ("0 0 0 0": no such group)."""
    cs = [c for c in controls(pi) if c["group"] == g]
    if not cs:
        return (0, 0, 0, 0)
    boxes, kind = [c["box"] for c in cs], cs[0]["kind"]
    x0, y0 = min(b[0] for b in boxes) - TAG_GAP[kind][1 if g % 2 else 0], GROUP_Y[kind]
    return (x0, y0, max(b[0] + b[2] for b in boxes) + 2 - x0, max(b[1] + b[3] for b in boxes) + 2 - y0)


def on(p):
    return "IndexedEnabling/1/2/%s" % p.handle


def off(p):
    return "IndexedEnabling/0/2/%s" % p.handle


def states_of(pi, ctl, params):
    """The looks of one control: [dict(view, dim, handles, label, beat)], the lit one first. The MPC shows a look
    while all its handles are valid; exactly one look of a control is valid at a time (handles None: always).
    view names the gray drawing that supplies the look's pictures.

    The rules:
      Stereo Link on    channel 2 follows channel 1, so its controls are idle. LFO Link stays live: Invert flips
                        channel 2's LFO.
      LFO Link Normal or Invert, Stereo Link off    channel 2's LFO Rate, LFO Wave and Beat follow channel 1's.
      Tempo Sync on     LFO Rate is idle and its cell shows the Beat. Tempo Sync off: Beat is idle."""
    name = ctl["name"]
    link, sync, lfo = params[LINK], params[SYNC], params[LFOLINK]
    b, ch2, lab = base(name), name.endswith(" 2"), ctl["label"]
    own = "IndexedEnabling/0/3/%s" % lfo.handle
    lit = lambda h: dict(view=None, dim=False, handles=h, label=lab, beat=None)
    dim = lambda view, h, label=lab, beat=None: dict(view=view, dim=True, handles=h, label=label, beat=beat)
    f_lab = {"LFO Rate": "FOLLOWS 1", "LFO Wave": "LFO WAVE FOLLOWS 1", "Beat": "BEAT 2 FOLLOWS 1"}.get(b, lab)
    follows = [dim("lfo", [off(link), "IndexedEnabling/%d/3/%s" % (i, lfo.handle)], f_lab) for i in (1, 2)]
    if b == "LFO Rate":
        beat = params["Beat " + name[-1]]
        if ch2:
            return [lit([off(link), own, off(sync)]), dim("link", [on(link)]), dim("sync", [off(link), own, on(sync)], "SYNC BEAT", beat)] + follows
        return [lit([off(sync)]), dim("sync", [on(sync)], "SYNC BEAT", beat)]
    if b == "Beat":
        if ch2:
            return [lit([off(link), own, on(sync)]), dim("link", [on(link)], f_lab), dim("sync", [off(link), own, off(sync)], lab + " SYNC OFF")] + follows
        return [lit([on(sync)]), dim("sync", [off(sync)], lab + " SYNC OFF")]
    if b == "LFO Wave" and ch2:
        return [lit([off(link), own]), dim("link", [on(link)])] + follows
    if ch2:
        return [lit([off(link)]), dim("link", [on(link)])]
    return [lit(None)]


def look_in(view, states):
    """A control's look in a gray drawing (None: lit there)."""
    for st in states:
        if st["view"] == view and st["dim"]:
            return st
    return None


# --------------------------------------------------------------------------------------------
# The pages' static drawing
# --------------------------------------------------------------------------------------------
def spacing(label):
    return .5 if len(label) < 14 else 0


def static_svg(ctl, look):
    """A control's fixed parts: lit, or gray with the look's label."""
    x, y, w, h = ctl["box"]
    label, col = (look or ctl)["label"], DIMTXT if look is not None else LAB
    if ctl["kind"] == "knob":
        return arc(x + 54, y + 58, 51, -135, 135, TRACK, 5) + T(x + 10, y + 139, label, 22, col, 600, ls=spacing(label))
    if ctl["kind"] == "pill":
        return T(x + PILL_PAD, y + LABEL_Y, label, 22, col, 600, ls=spacing(label)) + R(x + PILL_PAD, y + SEG_Y, w - 2 * PILL_PAD, 54, 27, PILL)
    return ""


def page_svg(pi, view, params):
    """A whole page without the curves. view None: everything lit. "link", "sync", "lfo": controls with a gray
    look of that name appear gray; main() cuts the gray cells from these drawings."""
    o = R(0, 0, W, H, 0, PAPER) + T(40, 58, "Changeling", 46, INK, 700, ls=-1)
    o += T(296, 52, "ENV", 22, LAB, 600, ls=1)
    for c, (bx, by, bw, bh) in enumerate(ENV_BAR):
        o += R(350, by, 14, 14, 3, ACCENT[c]) + T(378, by + 14, str(c + 1), 22, INK, 700, "middle") + R(bx, by, bw, bh, 7, PILL)
    if pi < 2:
        mx, my, mw, mh = MARK
        o += R(mx, my, mw, mh, 26, ACCENT[pi]) + T(mx + mw / 2.0, my + 35, "CHANNEL %d" % (pi + 1), 23, "#ffffff" if pi == 0 else INK, 700, "middle", .5)
        if pi == 1 and view == "link":
            o += T(NOTE[0] + NOTE[2] - 4, NOTE[1] + 35, "CONTROLS FOLLOW CHANNEL 1", 23, INK, 700, "end", .3)
    else:
        o += R(1098, 18, 142, 52, 26, INK) + T(1169, 53, "MASTER", 23, PAPER, 700, "middle", .5)
    for ctl in controls(pi):
        o += static_svg(ctl, look_in(view, states_of(pi, ctl, params)) if view else None)
    return o


# --------------------------------------------------------------------------------------------
# Sprites (transparent pictures): every moving or switching part
# --------------------------------------------------------------------------------------------
def knob_disc(v, fill):
    c = DISC / 2.0
    p = pt(c, c, 25, -135 + 270 * v)
    return f'<circle cx="{c}" cy="{c}" r="42" fill="{fill}"/><circle cx="{p[0]:.2f}" cy="{p[1]:.2f}" r="7.5" fill="{PAPER}"/>'


def seg_svg(w, seg, sel, dim):
    fill, ink = (DIMSEL if dim else INK), (PAPER if sel else DIMPILL if dim else INK)
    o = R(4, 4, w - 8, 46, 23, fill) if sel else ""
    if isinstance(seg, str):
        return o + T(w / 2.0, 35, seg, 23, ink, 700, "middle")
    return o + f'<path d="{WAVE[seg]}" transform="translate({w / 2.0} 27)" fill="none" stroke="{ink}" stroke-width="3.4" stroke-linejoin="round"/>'


def pill_file(ctl, j, sel, dim):
    return "pill_%s_%d_%s%s.png" % (tag_of(ctl["name"]), j, "on" if sel else "off", "_dim" if dim else "")


def sprites():
    """[(file name or key, (x, y, w, h), svg)]: every moving or switching part, in its own coordinates."""
    out = []
    for f in range(KNOB_FRAMES):
        v = f / (KNOB_FRAMES - 1.0)
        out.append((("disc", f), (0, 0, DISC, DISC), knob_disc(v, INK)))
        out.append((("disc_dim", f), (0, 0, DISC, DISC), knob_disc(v, DIMFILL)))
    for f in range(ARC_FRAMES):
        a = -135 + 270 * f / (ARC_FRAMES - 1.0)
        for tag, col in (("blue", BLUE), ("orange", ORANGE), ("ink", INK)):
            out.append((("arc_" + tag, f), (0, 0, ARC_W, ARC_H), arc(54, 54, 51, -135, a, col, 5)))
            if tag != "ink":
                out.append((("arc_%s_bi" % tag, f), (0, 0, ARC_W, ARC_H), arc(54, 54, 51, 0, a, col, 5)))
    for f in range(ENV_FRAMES):
        bw, bh = ENV_BAR[0][2:]
        out.append((("env", f), (0, 0, bw, bh), R(0, 0, max(bh, bw * f / (ENV_FRAMES - 1.0)), bh, 7, INK) if f else ""))
    seen = set()
    for pi in range(3):
        for ctl in controls(pi):
            if ctl["kind"] == "pill":
                for j, (sx, sy, sw, sh) in enumerate(seg_boxes(ctl)):
                    for sel in (0, 1):
                        for dim in (0, 1):
                            name = pill_file(ctl, j, sel, dim)
                            if name not in seen:
                                seen.add(name)
                                out.append((name, (0, 0, sw, sh), seg_svg(sw, ctl["segs"][j], sel, dim)))
    bw, bh = LINKBTN[2:]
    out.append(("link_on.png", (0, 0, bw, bh), R(0, 0, bw, bh, 26, INK) + T(bw / 2.0, 35, "LINK ON", 23, PAPER, 700, "middle", .5)))
    out.append(("link_off.png", (0, 0, bw, bh), R(1.5, 1.5, bw - 3, bh - 3, 24.5, PAPER, INK, 2.5) + T(bw / 2.0, 35, "LINK OFF", 23, INK, 700, "middle", .5)))
    return out


# --------------------------------------------------------------------------------------------
# Rendering (SVG through headless Edge)
# --------------------------------------------------------------------------------------------
def edge_path():
    for var in ("ProgramFiles(x86)", "ProgramFiles"):
        p = os.path.join(os.environ.get(var, ""), "Microsoft", "Edge", "Application", "msedge.exe")
        if os.path.isfile(p):
            return p
    sys.exit("make_skin: Microsoft Edge not found (it renders the SVG drawings)")


def render(body, w, h):
    """An SVG drawing as an RGBA image of w x h."""
    css = "".join("@font-face{font-family:B;src:url(file:///%s/BarlowSemiCondensed-%s.ttf);font-weight:%d}" % (FONTS.replace("\\", "/"), a, wt) for a, wt in (("SemiBold", 600), ("Bold", 700)))
    html = ('<!doctype html><meta charset="utf-8"><style>%shtml,body{margin:0;overflow:hidden;background:transparent}svg{display:block;font-family:B}</style>'
            '<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d">%s</svg>' % (css, w, h, w, h, body))
    d = tempfile.mkdtemp(prefix="chgskin")
    try:
        page, shot = os.path.join(d, "p.html"), os.path.join(d, "p.png")
        with open(page, "w", encoding="utf-8") as f:
            f.write(html)
        subprocess.run([edge_path(), "--headless=new", "--disable-gpu", "--hide-scrollbars", "--allow-file-access-from-files", "--default-background-color=00000000",
                        "--window-size=%d,%d" % (max(w, 600), max(h, 400)), "--virtual-time-budget=3000", "--user-data-dir=" + os.path.join(d, "u"),
                        "--screenshot=" + shot, "file:///" + page.replace("\\", "/")], capture_output=True, timeout=120)
        if not os.path.isfile(shot):
            sys.exit("make_skin: Edge wrote no picture")
        im = Image.open(shot).convert("RGBA").crop((0, 0, w, h))
        im.load()
        return im
    finally:
        shutil.rmtree(d, ignore_errors=True)


def render_sprites(items, pool):
    """{key: image}. Packs the sprites on sheets, each in its own clipped viewport, and cuts them apart."""
    sheets, cur, x, y, row = [], [], 0, 0, 0
    for key, (bx, by, bw, bh), svg in items:
        if x + bw > 1900:
            x, y, row = 0, y + row + 2, 0
        if y + bh > 2300:
            sheets.append(cur)
            cur, x, y, row = [], 0, 0, 0
        cur.append((key, x, y, bw, bh, f'<svg x="{x}" y="{y}" width="{bw}" height="{bh}" viewBox="{bx} {by} {bw} {bh}">{svg}</svg>'))
        x, row = x + bw + 2, max(row, bh)
    sheets.append(cur)
    out = {}
    for sheet, im in zip(sheets, pool.map(lambda sh: render("".join(s[5] for s in sh), 1900, max(s[2] + s[4] for s in sh)), sheets)):
        for key, sx, sy, bw, bh, _svg in sheet:
            out[key] = im.crop((sx, sy, sx + bw, sy + bh))
    return out


def stack(frames):
    w, h = frames[0].size
    out = Image.new("RGBA", (w, h * len(frames)), (0, 0, 0, 0))
    for i, f in enumerate(frames):
        out.paste(f, (0, i * h))
    return out


def crop(im, box):
    x, y, w, h = box
    return im.crop((x, y, x + w, y + h))


def check_tag_room():
    """Every Q tag stays clear of the controls, and the Q-Link rectangles stay off the curves and each other."""
    for pi in range(3):
        ink, rings = [], []
        for x, y, w, h, kind in [c["box"] + (c["kind"],) for c in controls(pi)]:
            if kind == "knob":
                rings.append((x + 54, y + 58))
                ink.append((x + 10, y + 120, w - 10, h - 120))
            elif kind == "pill":
                ink.append((x + PILL_PAD, y + LABEL_Y - 16, w - 2 * PILL_PAD, h - LABEL_Y + 16))
        rects = [r for r in (group_rect(pi, g) for g in range(4)) if r[2]]
        hit = lambda p, q: p[0] < q[0] + q[2] and q[0] < p[0] + p[2] and p[1] < q[1] + q[3] and q[1] < p[1] + p[3]
        for i, q in enumerate(rects):
            if q[0] < 0 or q[1] < CURVE_BOT or q[0] + q[2] > W or q[1] + q[3] > H or any(hit(q, o) for o in rects[:i]):
                sys.exit("make_skin: no room for the Q-Link rectangle %s" % (q,))
            near = lambda c: math.hypot(c[0] - min(max(c[0], q[0]), q[0] + QTAG), c[1] - min(max(c[1], q[1]), q[1] + QTAG))
            if any(hit((q[0], q[1], QTAG, QTAG), o) for o in ink) or any(near(c) < 54 for c in rings):
                sys.exit("make_skin: the Q tag of %s covers a control" % (q,))


def check_text_fits():
    f = ImageFont.truetype(os.path.join(FONTS, "BarlowSemiCondensed-SemiBold.ttf"), 22)
    for text, room in (("FOLLOWS 1", 134), ("LFO DEPTH", 134), ("RESONANCE", 134), ("BEAT 2 FOLLOWS 1", 172), ("BEAT 2 SYNC OFF", 172), ("LFO WAVE FOLLOWS 1", 300), ("TEMPO SYNC", 178)):
        if f.getlength(text) + (len(text) - 1) * spacing(text) > room:
            sys.exit('make_skin: "%s" is too wide for its place' % text)


# --------------------------------------------------------------------------------------------
# TUI.json / Q-Links.json
# --------------------------------------------------------------------------------------------
def text_label(color, handle, height, style="Bold"):
    return G.obj(("version", 1),
                 ("textStyle", G.obj(("version", 1),
                                     ("font", G.obj(("version", 1), ("name", "Titillium Web"), ("style", style), ("height", float(height)))),
                                     ("colour", color), ("justification", "left verticallyCentred"), ("case", "Original"))),
                 ("type", "Value"), ("handleName", handle))


def focus_entry(w, h):
    data = G.obj(("version", 1), ("backgroundColour", argb(INK, 0x0c)), ("outlineColour", argb(INK)),
                 ("backgroundInset", 1.0), ("outlineThickness", 2.0))
    return G.entry("focus", "Focus", data, "0 0 %d %d" % (w, h), "No", "Show", "WhenFocussed")


def image_entry(name, image, bounds, invalidating=None):
    data = G.obj(("version", 2), ("imageType", "Regular"), ("colour", "0"), ("image", image))
    return G.entry(name, "Image", data, "%d %d %d %d" % tuple(bounds), "No", "Show", "Always", invalidating=invalidating)


def film_entry(name, image, frames, handle, bounds, invalidating=None):
    data = G.obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", image),
                 ("numFrames", frames), ("handleName", handle))
    return G.entry(name, "Image", data, "%d %d %d %d" % tuple(bounds), "No", "Show", "Always", invalidating=invalidating)


def button_entry(name, on_img, off_img, bid, group, bounds, inv):
    return G.entry(name, "Button", G.button_data(on_img, off_img, bid, group), "%d %d %d %d" % tuple(bounds), "No", "Show", "Always", invalidating=inv)


def pad_entry(name, image, handle, box, inv=None):
    """A picture that slides sideways with a parameter: an XYPad one puck high."""
    data = G.obj(("version", 1), ("xPositionHandle", handle), ("yPositionHandle", handle), ("image", image))
    return G.entry(name, "XYPad", data, "%d %d %d %d" % tuple(box), "No", "Show", "Always", invalidating=inv)


def arc_tag(pi, ctl):
    return "arc_%s%s" % (("blue", "orange", "ink")[pi], "_bi" if ctl["name"] in BIPOLAR else "")


def component(pi, ctl, states):
    """One control's component definition: a focus ring, then the parts of each look."""
    x, y, w, h = ctl["box"]
    k = ctl["kind"]
    ch = [focus_entry(w, h)]
    overlay, double = "knob overlay", False
    for i, st in enumerate(states):
        sfx, dim, inv = " %d" % i if i else "", st["dim"], st["handles"]
        if k == "knob":
            overlay, double = ("knob overlay bipolar" if ctl["name"] in BIPOLAR else "knob overlay"), True
            if not dim:
                ch.append(film_entry("arc" + sfx, arc_tag(pi, ctl) + ".png", ARC_FRAMES, "Data", (0, 4, ARC_W, ARC_H), inv))
            ch.append(G.entry("knob" + sfx, "Knob", G.knob_filmstrip_data("disc_dim.png" if dim else "disc.png", KNOB_FRAMES),
                              "%d %d %d %d" % (54 - DISC // 2, 58 - DISC // 2, DISC, DISC), "No", "Show", "Always", invalidating=inv))
            beat = st["beat"]
            ch.append(G.entry("value" + sfx, "Label", text_label(argb(DIMTXT if dim and beat is None else INK), beat.handle if beat is not None else "Data", 34),
                              "10 144 %d 32" % (w - 12), "No", "Show", "Always", invalidating=inv))
        elif k == "linkbtn":
            ch.append(button_entry("button" + sfx, "link_on.png", "link_off.png", 1, 1, (0, 0, w, h), inv))
        elif k == "pill":
            for j, sb in enumerate(seg_boxes(ctl)):
                ch.append(button_entry("choice %d%s" % (j, sfx), pill_file(ctl, j, 1, dim), pill_file(ctl, j, 0, dim), j, len(ctl["segs"]), sb, inv))
    return G.component_definition(G.control_actions(overlay, double_click=double), ch, "00000000")


def dim_file(pi, ctl, view):
    return "dim_%s_%s_%s.png" % (PAGE_TAG[pi], ctl["name"].lower().replace(" ", ""), view)


def curve_entries(c, params, back):
    """Channel c's curve (0 or 1): base, band and head for every resonance step, with the conditions that show
    each. With Stereo Link on, channel 2 takes its step from channel 1's Reso, and the back curve shows only on
    LFO Link Invert, when the two curves differ."""
    tag, pos, link = ("blue", "orange")[c], params[METERS[c]].handle, params[LINK]
    step = lambda i, r: "IndexedEnabling/%d/%d/%s" % (i, N_RESO, params["Reso %d" % r].handle)
    linked = [on(link)] + (["IndexedEnabling/2/3/%s" % params[LFOLINK].handle] if back else [])
    cases = [(linked, 1, " linked"), ([off(link)], c + 1, "")] if back or c == 1 else [([], 1, "")]
    out = []
    for gate, reso, sfx in cases:
        out.append(pad_entry("curve %d base%s" % (c + 1, sfx), "curve_%s_base.png" % tag, pos, BASE_BOX, gate or None))
        for i in range(N_RESO):
            inv = gate + [step(i, reso)]
            if band_box(i)[3] > 0:
                out.append(pad_entry("curve %d band %d%s" % (c + 1, i, sfx), "curve_%s_band_%02d.png" % (tag, i), pos, band_box(i), inv))
            out.append(pad_entry("curve %d head %d%s" % (c + 1, i, sfx), "curve_%s_head_%02d.png" % (tag, i), pos, head_box(i), inv))
    return out


def build_tui(params):
    defs, tabs, referenced = [], [], {}
    link = params[LINK]
    for pi in range(3):
        children = [image_entry("background", "bg_%s.png" % PAGE_TAG[pi], (0, 0, W, H))]
        front = 1 if pi == 1 else 0
        children += curve_entries(1 - front, params, True) + curve_entries(front, params, False)
        if SHIELD:
            children.append(image_entry("curve shield", "hit_area.png", (0, HEAD_H, W, CURVE_BOT - HEAD_H)))
        if pi < 2:
            col, big = argb(INK), "%d %d %d %d" % BIG
            if pi == 0:
                children.append(G.entry("cutoff", "Label", text_label(col, params["Cutoff 1"].handle, 72), big, "No", "Show", "Always"))
            else:
                children.append(G.entry("cutoff", "Label", text_label(col, params["Cutoff 2"].handle, 72), big, "No", "Show", "Always", invalidating=[off(link)]))
                children.append(image_entry("follows note", "note_follow.png", NOTE, [on(link)]))
        for c in range(2):
            children.append(film_entry("env %d" % (c + 1), "env_bar.png", ENV_FRAMES, params[METERS[2 + c]].handle, ENV_BAR[c]))
        cs = [(ctl, states_of(pi, ctl, params)) for ctl in controls(pi)]
        for ctl, states in cs:                               # the gray cells go under the controls
            for i, st in enumerate(states):
                if st["dim"]:
                    children.append(image_entry("dim %s %d" % (ctl["name"], i), dim_file(pi, ctl, st["view"]), ctl["box"], st["handles"]))
        for ctl, states in cs:
            p = params[ctl["name"]]
            referenced[p.index] = p
            dname = "chg %s %s" % (PAGE_TAG[pi], ctl["name"])
            defs.append((dname, component(pi, ctl, states)))
            children.append(G.entry(p.name, dname, G.obj(("version", 1), ("handleName", "Data")), "%d %d %d %d" % ctl["box"], "Yes", "Hide", "Always", remap=[("Data", p.handle)]))
        tabs.append(G.obj(("version", 1), ("tabName", PAGE_NAMES[pi]), ("fnKeyIndex", pi), ("fnKeySubIndex", 0),
                          ("componentDefinition", G.component_definition([], children, argb(PAPER))),
                          ("qlinkBoundsData", ["%d %d %d %d" % group_rect(pi, g) for g in range(4)])))
    defs.append(("knob overlay", G.overlay_component("KnobOverlay", G.knob_overlay_data(False), "ff1b1c1e")))
    defs.append(("knob overlay bipolar", G.overlay_component("KnobOverlay", G.knob_overlay_data(True), "ff1b1c1e")))
    replacements = [G.obj(("key", p.handle), ("value", list(p.choices))) for _, p in sorted(referenced.items()) if p.is_discrete]
    page_data = G.obj(
        ("version", 1),
        ("componentDefinitions", G.obj(("version", 2), ("importFiles", []),
                                       ("localComponentDefinitions", [G.obj(("key", k), ("value", v)) for k, v in defs]))),
        ("replacementStrings", replacements),
        ("info", G.obj(("version", 1), ("type", "CompleteDescription"))),
        ("tabs", tabs))
    return G.obj(("pageData", page_data))


def build_qlinks(params):
    """Rows of four, Bank Direction "RowTopDown": place s of group g is Q-Link 13 + s - 4 g. An MPC with four
    knobs steps through the groups in order; one with 16 knobs shows each group as a row."""
    entries, first = [], None
    for pi in range(3):
        assigned = {13 + c["slot"] - 4 * c["group"]: params[c["name"]].index for c in controls(pi) if c["group"] is not None}
        first = first or assigned
        qmap = G.Obj(("Q-Link %d" % q, assigned.get(q, -1)) for q in range(1, 17))
        entries.append(G.obj(("Tab", pi + 1), ("SubTab", 1), ("Bank Direction", "RowTopDown"), ("Q-Links", qmap)))
    program = G.Obj(("Q-Link %d" % q, first.get(q, -1)) for q in range(1, 17))
    return G.obj(("version", 4),
                 ("info", G.obj(("version", 1), ("type", "CompleteDescription"))),
                 ("Screen Mode Q-Links", G.obj(("version", 4), ("map", entries))),
                 ("Program Mode Q-Links", program))


# --------------------------------------------------------------------------------------------
# Mock-ups
# --------------------------------------------------------------------------------------------
MOCKS = [   # (state, {parameter: choice name or 0..1})
    ("default", {"Filter Pos 1": 27 / 64.0, "Filter Pos 2": 27 / 64.0, "Env Level 1": 0.3, "Env Level 2": 0.3}),
    ("link_off", {"Stereo Link": "Off", "Filter Pos 1": 30 / 64.0, "Filter Pos 2": 45 / 64.0, "Env Level 1": 0.25, "Env Level 2": 0.8, "Reso 2": 0.3,
                  "Env Mode 2": "Gate", "VCA 2": "On", "LFO To 2": "Both", "LFO Wave 2": "Down"}),
    ("sync_on", {"Tempo Sync": "On", "Filter Pos 1": 36 / 64.0, "Filter Pos 2": 36 / 64.0, "Env Level 1": 0.6, "Env Level 2": 0.6}),
    ("linked_invert", {"LFO Link": "Invert", "Filter Pos 1": 22 / 64.0, "Filter Pos 2": 40 / 64.0, "Env Level 1": 0.4, "Env Level 2": 0.4}),
    ("lfo_invert", {"Stereo Link": "Off", "LFO Link": "Invert", "Filter Pos 1": 20 / 64.0, "Filter Pos 2": 44 / 64.0, "Env Level 1": 0.5, "Env Level 2": 0.5, "Reso 1": 0.8}),
] + [("pos_%03d" % int(p * 100), {"Stereo Link": "Off", "Filter Pos 1": p, "Filter Pos 2": 1 - p, "Reso 2": 0.75, "Env Level 1": p, "Env Level 2": 1 - p}) for p in (0, .25, .5, .75, 1)] \
  + [("reso_%02d" % r, {"Reso 1": r / 10.0, "Filter Pos 1": 26 / 64.0, "Filter Pos 2": 44 / 64.0}) for r in (0, 5, 8, 10)]


def make_mockups():
    """Renders every page in each MOCKS state with the SDK's preview renderer. It draws each XYPad's picture at
    pad_left(), so the mock-ups show the curves from the skin's own pictures and boxes."""
    import preview_ui as PV
    plain = PV.Renderer.draw_widget

    def draw_widget(self, canvas, ctype, data, label, rect, el, folder, maps, dimmer=False):
        if ctype != "XYPad":
            return plain(self, canvas, ctype, data, label, rect, el, folder, maps, dimmer)
        e, img = self.model.resolve(PV.remap(data["xPositionHandle"], maps)), self.image(data["image"], folder)
        if e.valid and img is not None:
            layer = Image.new("RGBA", canvas.size, (0, 0, 0, 0))
            layer.paste(img, (int(round(pad_left(rect, img.width, e.value))), int(round(rect[1] + (rect[3] - img.height) / 2.0))))
            canvas.alpha_composite(layer)

    raw = json.load(open(PARAMS, encoding="utf-8")).get("params", [])
    qlinks = PV.validate.load_json_last_wins(os.path.join(SKINS, "Q-Links.json")).get("Screen Mode Q-Links") or {}
    fonts = PV.Fonts()
    problems = 0
    for f in os.listdir(PREVIEW):
        if f.startswith("mock_"):
            os.remove(os.path.join(PREVIEW, f))
    PV.Renderer.draw_widget = draw_widget
    try:
        for state, sets in MOCKS:
            overrides = PV.parse_overrides(["%s=%s" % kv for kv in sets.items()], raw)
            tabs, probs, _counts = PV.render_file(os.path.join(SKINS, "TUI.json"), raw, overrides, qlinks, fonts, False, {})
            for tname, img, _s in tabs:
                img.convert("RGB").save(os.path.join(PREVIEW, "mock_paper_%s_%s.png" % (tname.lower().replace(" ", ""), state)))
            for msg, _rect in probs:
                problems += 1
                print("make_skin: preview WARN (%s): %s" % (state, msg))
    finally:
        PV.Renderer.draw_widget = plain
    return problems


# --------------------------------------------------------------------------------------------
def main():
    global SKINS, PREVIEW
    ap = argparse.ArgumentParser(description="Draws the Changeling skin.")
    ap.add_argument("--out", help="write DIR/skins and DIR/preview instead of skins/ and build/preview/")
    args = ap.parse_args()
    if args.out:
        SKINS, PREVIEW = os.path.join(args.out, "skins"), os.path.join(args.out, "preview")
    if not os.path.isfile(PARAMS):
        sys.exit("make_skin: %s not found. Run tools/build.py first." % PARAMS)
    plist = G.load_params(PARAMS)
    params = {p.name: p for p in plist}
    shown = {c["name"] for pi in range(3) for c in controls(pi)}
    for name in sorted(shown) + METERS:
        if name not in params:
            sys.exit('make_skin: the plugin has no "%s" parameter' % name)
    for pi in range(3):
        for c in controls(pi):
            if c["kind"] == "pill" and len(params[c["name"]].choices) != len(c["segs"]):
                sys.exit('make_skin: "%s" has %d choices but %d segments' % (c["name"], len(params[c["name"]].choices), len(c["segs"])))
    missing = [p.name for p in plist if p.name not in shown and p.name not in METERS]
    if missing:
        print("make_skin: NOTE: parameters not on any page: " + ", ".join(missing))
    check_text_fits()
    check_tag_room()

    views = [(pi, v) for pi in range(3) for v in (None, "link", "sync", "lfo")]
    with ThreadPoolExecutor(6) as pool:
        sp_future = pool.submit(render_sprites, sprites(), pool)
        pages = dict(zip(views, pool.map(lambda pv: render(page_svg(pv[0], pv[1], params), W, H), views)))
        sp = sp_future.result()

    images = {"hit_area.png": Image.new("RGBA", (8, 8), (0, 0, 0, 0))}
    for pi in range(3):
        images["bg_%s.png" % PAGE_TAG[pi]] = pages[(pi, None)].convert("RGB")
        for ctl in controls(pi):
            for st in states_of(pi, ctl, params):
                if st["dim"]:
                    images[dim_file(pi, ctl, st["view"])] = crop(pages[(pi, st["view"])], ctl["box"]).convert("RGB")
    images["note_follow.png"] = crop(pages[(1, "link")], NOTE).convert("RGB")
    for key, im in sp.items():
        if isinstance(key, str):
            images[key] = im
    for tag, n in [("disc", KNOB_FRAMES), ("disc_dim", KNOB_FRAMES), ("env", ENV_FRAMES)] + [(t, ARC_FRAMES) for t in ("arc_blue", "arc_blue_bi", "arc_orange", "arc_orange_bi", "arc_ink")]:
        images[("env_bar" if tag == "env" else tag) + ".png"] = stack([sp[(tag, f)] for f in range(n)])
    for tag, col in (("blue", BLUE), ("orange", ORANGE)):
        images["curve_%s_base.png" % tag] = block_image(BASE_BOX[3], col)
        for i in range(N_RESO):
            images["curve_%s_head_%02d.png" % (tag, i)] = head_image(i, col)
            if band_box(i)[3] > 0:
                images["curve_%s_band_%02d.png" % (tag, i)] = block_image(band_box(i)[3], col)

    os.makedirs(SKINS, exist_ok=True)
    os.makedirs(PREVIEW, exist_ok=True)
    for f in os.listdir(SKINS):
        if f.lower().endswith((".png", ".json")):
            os.remove(os.path.join(SKINS, f))
    tui = G.dump_json(build_tui(params))
    for f in sorted(f for f in images if '"%s"' % f not in tui):
        del images[f]
    for f, im in images.items():
        im.save(os.path.join(SKINS, f), optimize=True)
    with open(os.path.join(SKINS, "TUI.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(tui + "\n")
    with open(os.path.join(SKINS, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(G.dump_json(build_qlinks(params)) + "\n")

    size = lambda im: im.width * im.height * 4 / 1048576.0
    top = sorted(images.items(), key=lambda kv: -size(kv[1]))[:5]
    curves = sum(size(im) for f, im in images.items() if f.startswith("curve_"))
    on_disk = sum(os.path.getsize(os.path.join(SKINS, f)) for f in os.listdir(SKINS)) / 1024.0
    problems = make_mockups()
    print("make_skin: wrote %d files to %s (%.0f KB on disk)" % (len(os.listdir(SKINS)), SKINS, on_disk))
    print("make_skin: pictures take %.1f MB decoded in all (curves %.1f MB); the largest: %s" % (sum(size(im) for im in images.values()), curves, ", ".join("%s %.1f MB" % (f, size(im)) for f, im in top)))
    print("make_skin: mock-ups in %s (%d preview warning%s)" % (PREVIEW, problems, "" if problems == 1 else "s"))


if __name__ == "__main__":
    main()
