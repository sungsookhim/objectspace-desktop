#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
"""Objectspace's isometric icon set (set A: System Setup objects; set B: special folders; set C: data files; set D: the basic kinds; set E: Objectspace's own icons redrawn).

Style: isometric pixel art after BeOS / OS/2 Warp 4, 2:1 lines (2 across
for 1 down; verticals straight), light from the upper left (top lightest,
left-facing sides middle, right-facing sides dark). The master is 256 px;
every size is drawn on its own from the same shapes (not scaled down), so
lines stay one pixel apart and the outline keeps a whole-pixel width.

Two variants:
  outline   - a dark outline round each shape, at least 1 px at every
              size; inner edges drawn from 48 px up
  flat      - no outline: faces told apart by their shades alone

Run from the tree's top:
  python3 tools/icons/make_iso.py OUTDIR [--set A..E] [--sizes 256,128,96,64,32]
Writes OUTDIR/set-X/VARIANT/NAME-SIZE.png and contact sheets (needs Pillow)."""
import argparse
import math
import os

from PIL import Image, ImageDraw, ImageFilter, ImageFont

INK = (34, 30, 44, 255)

# materials (base colours; faces are shaded from these)
PLASTIC = (204, 202, 194)
PLASTIC_L = (226, 224, 216)
PLASTIC_D = (150, 150, 148)
CABINET = (84, 80, 92)
SCREEN = (52, 98, 188)
SCREEN_L = (120, 160, 230)
TEAL = (0, 128, 128)
PAPER = (246, 242, 226)
PAPER_Y = (236, 222, 176)
WOOD = (200, 150, 88)
METAL = (168, 174, 186)
RED = (210, 58, 48)
YELLOW = (242, 196, 44)
GREEN = (60, 168, 74)
BLUE = (58, 108, 210)
PURPLE = (142, 90, 192)
WHITE = (250, 250, 248)
DARK = (54, 52, 60)
LCD = (28, 44, 34)
LCD_ON = (96, 232, 112)

TOP, LEFT, RIGHT = 1.0, 0.86, 0.66   # face shades


def shade(base, f):
    """A face's colour: lightened toward white above 0.86, darkened below."""
    if f >= LEFT:
        t = (f - LEFT) / (1.0 - LEFT) * 0.30
        c = [b + (255 - b) * t for b in base[:3]]
    else:
        c = [b * (f / LEFT) for b in base[:3]]
    return tuple(max(0, min(255, int(round(v)))) for v in c) + (255,)


def side_factor(nx, ny):
    """Shade of a vertical face by its outward normal: +y (faces left) is
    LEFT, +x (faces right) RIGHT, in steps (pixel art: few shades)."""
    a = math.degrees(math.atan2(ny, nx))       # 0: +x, 90: +y
    f = RIGHT + (LEFT - RIGHT) * (a / 90.0)
    f = max(0.56, min(0.96, f))
    return round(f / 0.05) * 0.05


def area(fp):
    return sum(fp[i][0] * fp[(i + 1) % len(fp)][1] - fp[(i + 1) % len(fp)][0] * fp[i][1] for i in range(len(fp))) / 2


def ccw(fp):
    return fp if area(fp) > 0 else fp[::-1]


def rrect(x0, x1, y0, y1, r, seg=5):
    pts = []
    for cx, cy, a0 in ((x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180), (x1 - r, y0 + r, 270)):
        for i in range(seg + 1):
            a = math.radians(a0 + 90 * i / seg)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return ccw(pts)


def ellipse(cx, cy, rx, ry, seg=32):
    return ccw([(cx + rx * math.cos(2 * math.pi * i / seg), cy + ry * math.sin(2 * math.pi * i / seg)) for i in range(seg)])


def rect(x0, x1, y0, y1):
    return ccw([(x0, y0), (x1, y0), (x1, y1), (x0, y1)])


def gear(cx, cy, r_out, r_in, teeth):
    pts = []
    for t in range(teeth):
        a = 2 * math.pi * t / teeth
        w = math.pi / teeth
        for da, r in ((-w * 0.95, r_in), (-w * 0.55, r_out), (w * 0.15, r_out), (w * 0.55, r_in)):
            pts.append((cx + r * math.cos(a + da), cy + r * math.sin(a + da)))
    return ccw(pts)


def ring_arrow(cx, cy, r0, r1, a0, a1, seg=28):
    """A ring from angle a0 to a1 (degrees) with an arrow head at a1."""
    a0, a1 = math.radians(a0), math.radians(a1)
    step = [a0 + (a1 - a0) * i / seg for i in range(seg + 1)]
    rm, s = (r0 + r1) / 2, 1 if a1 > a0 else -1
    out = [(cx + r1 * math.cos(a), cy + r1 * math.sin(a)) for a in step]
    head = [(cx + (r1 + 12) * math.cos(a1), cy + (r1 + 12) * math.sin(a1)),
            (cx + rm * math.cos(a1 + s * 0.62), cy + rm * math.sin(a1 + s * 0.62)),
            (cx + (r0 - 12) * math.cos(a1), cy + (r0 - 12) * math.sin(a1))]
    inn = [(cx + r0 * math.cos(a), cy + r0 * math.sin(a)) for a in reversed(step)]
    return ccw(out + head + inn)


class Canvas:
    """World: x to the lower right, y to the lower left, z up; the viewer
    looks from +x+y. Screen: u = x - y, v = (x + y) / 2 - z (2:1)."""

    def __init__(self, n, variant, fit=None, size=None):
        self.n, self.variant = n, variant
        # drawn for a desktop size: icons draw their small design (a bigger
        # identifying feature, fewer details) - not the master shrunk
        self.size = size or n                 # the size drawn for
        self.small = self.size <= 48
        self.rec = fit is None
        self.bbox = [1e9, 1e9, -1e9, -1e9]
        if not self.rec:
            self.k, self.ox, self.oy = fit
        self.im = Image.new("RGBA", (n, n), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.im)
        self.outline = max(1, round(n / 85))                        # 256: 3, 64 and down: 1
        self.inner = round(n / 128) if variant == "outline" else 0  # 256: 2, 128: 1, 64 and down: none

    tx = ty = tz = 0
    sc = 1.0

    def at(self, dx, dy, dz=0, sc=1.0):
        """Scale, then shift, what follows (at(0, 0) to stop)."""
        self.tx, self.ty, self.tz, self.sc = dx, dy, dz, sc

    def P(self, x, y, z):
        x, y, z = x * self.sc + self.tx, y * self.sc + self.ty, z * self.sc + self.tz
        u, v = x - y, (x + y) / 2 - z
        if self.rec:
            b = self.bbox
            b[0], b[1], b[2], b[3] = min(b[0], u), min(b[1], v), max(b[2], u), max(b[3], v)
            return (0, 0)
        return (round(self.ox + u * self.k), round(self.oy + v * self.k))

    # --- drawing

    def face(self, pts3, color, edge=True):
        pts = [self.P(*p) for p in pts3]
        if self.rec:
            return
        color = color if len(color) == 4 else color + (255,)
        self.d.polygon(pts, fill=color)
        if edge and self.inner:
            ec = tuple(int(c * 0.55) for c in color[:3]) + (255,)
            self.d.line(pts + [pts[0]], fill=ec, width=self.inner)

    def prism(self, fp, z0, h, base, top=None, smooth=None, lift=0.0, edges=True):
        """A footprint (x, y) extruded from z0 up by h."""
        fp = ccw(fp)
        smooth = len(fp) > 8 if smooth is None else smooth
        sides = []
        for i in range(len(fp)):
            (ax, ay), (bx, by) = fp[i], fp[(i + 1) % len(fp)]
            nx, ny = by - ay, -(bx - ax)
            if nx + ny > 1e-9:
                sides.append(((ax + ay + bx + by) / 2, (ax, ay), (bx, by), nx, ny))
        sides.sort(key=lambda s: s[0])
        for _, (ax, ay), (bx, by), nx, ny in sides:
            self.face([(ax, ay, z0), (bx, by, z0), (bx, by, z0 + h), (ax, ay, z0 + h)],
                      shade(base, side_factor(nx, ny) * (1 - lift) + TOP * lift), edge=edges and not smooth)
        if smooth and edges and self.inner and not self.rec:   # the side band's outer edge
            lo = [self.P(x, y, z0) for x, y in fp]
            self.d.line(lo + [lo[0]], fill=tuple(int(c * 0.45) for c in base) + (255,), width=self.inner)
        self.face([(x, y, z0 + h) for x, y in fp], shade(top or base, TOP), edge=edges)

    def dome(self, fp_at, z0, h, base, inset, layers=12):
        """A rounded top: fp_at(d) is the footprint inset by d; each layer
        steps in as a quarter circle does and turns lighter toward the top."""
        for i in range(layers):
            t = i / layers
            d = inset * (1 - math.sqrt(1 - t * t))
            self.prism(fp_at(d), z0 + h * t, h / layers + 0.01, base, lift=min(0.9, t ** 1.4), edges=False)

    def plate(self, pts2, O, U, W, N, t, base, edges=True, skip_end=None):
        """A flat polygon (u, v) on the plane O + u U + v W, t thick along N;
        faces shaded by their normals (any angle)."""
        def pt(u, v, w):
            return tuple(O[i] + u * U[i] + v * W[i] + w * N[i] for i in range(3))
        def f_of(n):
            l = math.sqrt(sum(a * a for a in n)) or 1
            n = [a / l for a in n]
            return 0.6 + 0.06 * n[0] + 0.26 * n[1] + 0.4 * n[2], sum(n)
        pts2 = pts2 if area(pts2) > 0 else pts2[::-1]
        for i in range(len(pts2)):
            (au, av), (bu, bv) = pts2[i], pts2[(i + 1) % len(pts2)]
            out2 = (bv - av, -(bu - au))                                    # outward in (u, v)
            n = tuple(out2[0] * U[k] + out2[1] * W[k] for k in range(3))
            f, vis = f_of(n)
            if vis <= 1e-9 or (skip_end and skip_end(au, av, bu, bv)):
                continue
            self.face([pt(au, av, 0), pt(bu, bv, 0), pt(bu, bv, t), pt(au, av, t)], shade(base, f), edges)
        for w, sgn in ((0, -1), (t, 1)):
            n = tuple(sgn * a for a in N)
            f, vis = f_of(n)
            if vis > 1e-9:
                self.face([pt(u, v, w) for u, v in pts2], shade(base, f), edges)

    def box(self, x0, x1, y0, y1, z0, z1, base, top=None):
        self.prism(rect(x0, x1, y0, y1), z0, z1 - z0, base, top)

    def on_y(self, y, pts2, color, edge=True):
        """A shape on the face y = const (it faces lower left): (x, z)."""
        self.face([(u, y, v) for u, v in pts2], color, edge)

    def on_x(self, x, pts2, color, edge=True):
        """A shape on the face x = const (it faces lower right): (y, z)."""
        self.face([(x, u, v) for u, v in pts2], color, edge)

    def on_z(self, z, pts2, color, edge=True):
        self.face([(u, v, z) for u, v in pts2], color, edge)

    def line(self, pts3, color, w):
        pts = [self.P(*p) for p in pts3]
        if self.rec:
            return
        self.d.line(pts, fill=color + (255,), width=max(1, round(w * self.k * self.sc)), joint="curve")

    def finish(self):
        if self.variant != "outline":
            return self.im
        t = self.outline
        mask = self.im.split()[3].point(lambda a: 255 if a else 0).filter(ImageFilter.MaxFilter(2 * t + 1))
        out = Image.new("RGBA", self.im.size, (0, 0, 0, 0))
        out.paste(Image.new("RGBA", self.im.size, INK), mask=mask)
        out.alpha_composite(self.im)
        return out


def circ(cx, cz, r, seg=28):
    return [(cx + r * math.cos(2 * math.pi * i / seg), cz + r * math.sin(2 * math.pi * i / seg)) for i in range(seg)]


def sq(x0, x1, z0, z1):
    return [(x0, z0), (x1, z0), (x1, z1), (x0, z1)]


# ------------------------------------------------------------------ icons

def mouse(c):
    c.line([(0, -50, 3), (2, -72, 2), (16, -86, 2), (40, -92, 2), (60, -86, 2)], DARK, 5)   # cable
    c.prism(rrect(-34, 34, -56, 56, 30), 0, 8, PLASTIC_D, top=PLASTIC)
    c.dome(lambda d: rrect(-34 + d, 34 - d, -56 + d, 56 - d, max(4, 30 - d)), 8, 26, PLASTIC, 24)
    top = 8 + 26
    c.line([(-17, -14, top - 3), (0, -12, top), (17, -14, top - 3)], PLASTIC_D, 3)   # buttons
    c.line([(0, -40, top - 4), (0, -12, top)], PLASTIC_D, 3)


def cone(c, y, cx, cz, r, depth, steps=6):
    """A speaker cone sunk into the face y: rings stepping in and back,
    then the dust cap standing out."""
    c.on_y(y + 0.1, circ(cx, cz, r + 4), DARK)                                # surround
    for k in range(steps):
        t = k / steps
        c.on_y(y - depth * t, circ(cx, cz, r * (1 - 0.7 * t)), shade((120, 118, 132), 0.62 + 0.3 * t), edge=False)
    for k in range(3):
        c.on_y(y - depth + 2 * k, circ(cx, cz, r * 0.32 * (1 - 0.18 * k)), shade((150, 148, 162), 0.7 + 0.12 * k), edge=False)


def note_shapes(x, z, beamed):
    """A note (or two joined by a beam) on a face: (x, z) polygons."""
    def head(hx, hz):
        a = math.radians(25)
        return [(hx + 9 * math.cos(t) * math.cos(a) - 6 * math.sin(t) * math.sin(a),
                 hz + 9 * math.cos(t) * math.sin(a) + 6 * math.sin(t) * math.cos(a))
                for t in [2 * math.pi * i / 16 for i in range(16)]]
    if not beamed:
        return [head(x, z), sq(x + 5.5, x + 9, z, z + 38),
                [(x + 9, z + 38), (x + 9, z + 28), (x + 20, z + 18), (x + 19, z + 26)]]
    x2, z2 = x + 26, z + 8
    return [head(x, z), head(x2, z2), sq(x + 5.5, x + 9, z, z + 38), sq(x2 + 5.5, x2 + 9, z2, z2 + 38),
            [(x + 5.5, z + 32), (x2 + 9, z2 + 32), (x2 + 9, z2 + 39), (x + 5.5, z + 39)]]


def note(c, y, x, z, beamed, col=DARK):
    for dy, cc in ((-3, shade(col, 0.5)), (0, col)):
        for shp in note_shapes(x, z, beamed):
            c.on_y(y + dy, shp, cc, edge=False)


def sound(c):
    c.box(0, 60, -52, -8, 0, 112, CABINET)
    c.box(2, 58, -8, -3, 2, 110, (100, 96, 110))                              # front baffle
    cone(c, -3, 30, 40, 19, 10)
    cone(c, -3, 30, 89, 9, 5, 4)
    if c.small:                                                               # one big note
        c.at(-30, 40, 30, 1.6)
        note(c, 0, 0, 0, True, BLUE)
        c.at(0, 0)
    else:
        note(c, 26, -14, 86, True, BLUE)                                      # music, in front
        note(c, 46, -30, 40, False, RED)


def scheme_palette(c):
    c.prism(ellipse(0, 0, 74, 54, 40), 0, 7, WOOD)
    c.on_z(7.1, ellipse(-46, 26, 10, 8, 16), shade(WOOD, 0.45), edge=False)   # thumb hole
    blobs = [((-52, -10), RED), ((-36, -32), YELLOW), ((-8, -42), GREEN),
             ((20, -40), BLUE), ((44, -26), PURPLE), ((56, -2), WHITE)]
    r = 11
    if c.small:                                                               # fewer, bigger
        blobs, r = [((-44, -14), RED), ((-14, -36), YELLOW), ((20, -34), BLUE), ((48, -10), GREEN)], 16
    for (x, y), col in sorted(blobs, key=lambda b: b[0][0] + b[0][1]):
        c.prism(ellipse(x, y, r, r, 16), 7, 6 if r < 14 else 9, col)
    c.box(-36, -22, 19, 25, 8, 13, (90, 70, 50))                              # brush: bristles
    c.box(-22, -10, 18, 26, 7, 14, METAL)                                     # ferrule
    c.box(-10, 66, 19, 25, 8, 13, RED)                                        # handle
    c.on_x(-36 - 0.1, sq(19, 25, 8, 13), BLUE)


def win(c, x0, x1, y, z0, z1, d=4, body=WHITE):
    """A window standing on the face y: frame, title bar with its buttons."""
    c.box(x0, x1, y - d, y, z0, z1, PLASTIC_L)
    c.on_y(y + 0.1, sq(x0 + 4, x1 - 4, z0 + 4, z1 - 16), body)
    c.on_y(y + 0.1, sq(x0 + 4, x1 - 4, z1 - 14, z1 - 4), (30, 40, 140))
    for k in range(3):
        bx = x1 - 14 - k * 11
        c.on_y(y + 0.2, sq(bx, bx + 8, z1 - 12, z1 - 6), PLASTIC_L, edge=False)


def system(c):
    """System: the computer as a whole - the case, its monitor showing the
    desktop, and the keyboard."""
    c.box(-58, 28, -26, -8, 0, 6, PLASTIC_D)                                  # monitor: base, neck
    c.box(-22, -8, -22, -12, 6, 30, PLASTIC_D)
    c.box(-46, 16, -40, -16, 42, 92, PLASTIC_D)                               # back
    c.box(-62, 32, -16, -4, 30, 104, PLASTIC)                                 # bezel
    c.on_y(-3.9, sq(-55, 25, 37, 97), TEAL)
    for z in (80, 62):
        c.on_y(-3.8, sq(-49, -39, z, z + 9), YELLOW, edge=False)
    c.on_y(-3.8, sq(-49, 25, 37, 43), PLASTIC_L, edge=False)                  # the bar along the screen's foot
    c.box(42, 82, -62, 6, 0, 112, PLASTIC)                                    # the case, facing as the monitor
    for z in (94, 80):                                                        # drive bays
        c.on_y(6.1, sq(48, 76, z, z + 10), PLASTIC_D)
        c.on_y(6.2, sq(52, 72, z + 4, z + 6), DARK, edge=False)
    c.on_y(6.1, circ(62, 26, 5, 12), PLASTIC_L)                               # power, lamp
    c.on_y(6.2, sq(53, 58, 12, 15), LCD_ON, edge=False)
    c.box(-62, 30, 12, 40, 0, 7, PLASTIC_L)                                   # keyboard
    for r in range(3):
        for k in range(10):
            x = -57 + k * 8.6
            y = 15 + r * 8
            c.on_z(7.1, rect(x, x + 6.5, y, y + 6), PLASTIC_D, edge=False)


def monitor(c, x0, x1, z0, z1, screen):
    """A monitor standing on its foot: base, neck, back, bezel, the picture."""
    cx = (x0 + x1) / 2
    c.box(cx - 22, cx + 22, -26, -8, 0, 6, PLASTIC_D)                         # base, neck
    c.box(cx - 7, cx + 7, -22, -12, 6, z0, PLASTIC_D)
    c.box(x0 + 12, x1 - 12, -40, -16, z0 + 10, z1 - 10, PLASTIC_D)            # back
    c.box(x0, x1, -16, -4, z0, z1, PLASTIC)                                   # bezel
    c.on_y(-3.9, sq(x0 + 6, x1 - 6, z0 + 6, z1 - 6), screen)
    c.on_y(-3.8, sq(x0 + 6, x1 - 6, z0 + 6, z0 + 11), PLASTIC_L, edge=False)  # the bar along the screen's foot


def screens(c):
    """Screens: two monitors side by side, the desktop across them."""
    monitor(c, -84, -2, 30, 96, TEAL)
    monitor(c, 4, 80, 30, 90, TEAL)
    for z in (76, 60):
        c.on_y(-3.7, sq(-76, -67, z, z + 8), YELLOW, edge=False)


def term_window(c, x0=-66, x1=56, z0=0, z1=104, y=0):
    """Objectspace Terminal's window: its frame, title bar, a prompt."""
    c.box(x0, x1, y - 6, y, z0, z1, PLASTIC_L)
    c.on_y(y + 0.1, sq(x0 + 4, x1 - 4, z1 - 16, z1 - 4), (30, 40, 140))
    c.on_y(y + 0.1, sq(x0 + 4, x1 - 4, z0 + 4, z1 - 18), (24, 26, 32))
    w = 9 if c.small else 5
    c.line([(x0 + 14, y + 0.2, 78), (x0 + 30, y + 0.2, 66), (x0 + 14, y + 0.2, 54)], LCD_ON, w)
    c.on_y(y + 0.2, sq(x0 + 38, x0 + 62, 52, 52 + w), LCD_ON, edge=False)


def terminal(c):
    """The Terminal object (0.8, the owner's choice A): the terminal's
    window, a gear before it (its settings)."""
    term_window(c)
    c.at(30, -14)
    c.on_y(0, gear(0, 22, 26, 17, 8), PLASTIC_D)
    c.on_y(0.1, circ(0, 22, 8, 16), PLASTIC_L)
    c.at(0, 0)


def terminal_colours(c):
    """The Terminal object, another (B): its window, colour chips beside it."""
    term_window(c, x0=-76, x1=30)
    for k, col in enumerate((RED, YELLOW, GREEN, BLUE)):
        z = 8 + k * 22
        c.box(36, 62, -4, 4, z, z + 18, col)
    if not c.small:
        for z, l in ((34, 40), (22, 26)):
            bar(c, 0.2, -62, -62 + l, z, 3.5, (60, 150, 80))


def terminal_monitor(c):
    """The Terminal object, another (C): a monitor showing a prompt."""
    monitor(c, -70, 62, 30, 104, (24, 26, 32))
    w = 9 if c.small else 5
    c.line([(-54, -3.7, 84), (-40, -3.7, 74), (-54, -3.7, 64)], LCD_ON, w)
    c.on_y(-3.7, sq(-34, -12, 60, 60 + w), LCD_ON, edge=False)


# glyphs on a face y = const, (x, z) centred on cx, cz, half-size h

def g_padlock(c, y, cx, cz, h):
    r = h * 0.55
    c.line([(cx + r * math.cos(math.radians(a)), y + 0.1, cz + h * 0.15 + r * math.sin(math.radians(a))) for a in range(0, 181, 15)],
           (110, 110, 118), h * 0.3)
    c.on_y(y + 0.2, sq(cx - h * 0.85, cx + h * 0.85, cz - h, cz + h * 0.2), (214, 168, 40))
    c.on_y(y + 0.3, circ(cx, cz - h * 0.4, h * 0.18, 10), DARK, edge=False)


def g_find(c, y, cx, cz, h):
    c.line([(cx + h * 0.2, y + 0.1, cz - h * 0.2), (cx + h * 0.9, y + 0.1, cz - h * 0.9)], DARK, h * 0.35)
    c.on_y(y + 0.2, circ(cx - h * 0.2, cz + h * 0.2, h * 0.68, 16), DARK, edge=False)
    c.on_y(y + 0.3, circ(cx - h * 0.2, cz + h * 0.2, h * 0.48, 16), (176, 214, 250), edge=False)


def g_power(c, y, cx, cz, h):
    r = h * 0.7
    c.line([(cx + r * math.cos(math.radians(a)), y + 0.1, cz - h * 0.1 + r * math.sin(math.radians(a))) for a in range(125, 416, 15)],
           RED, h * 0.28)
    c.line([(cx, y + 0.2, cz + h * 0.85), (cx, y + 0.2, cz + h * 0.05)], RED, h * 0.28)


def g_windows(c, y, cx, cz, h):
    for k in range(2):
        x0, z1 = cx - h * 0.9 + k * h * 0.6, cz + h * 0.8 - k * h * 0.6
        c.on_y(y + 0.1 + k * 0.1, sq(x0, x0 + h * 1.2, z1 - h, z1), WHITE, edge=False)
        c.on_y(y + 0.15 + k * 0.1, sq(x0, x0 + h * 1.2, z1 - h * 0.28, z1), (30, 40, 140), edge=False)


def g_folder(c, y, cx, cz, h):
    c.on_y(y + 0.1, [(cx - h, cz - h * 0.8), (cx + h, cz - h * 0.8), (cx + h, cz + h * 0.5), (cx - h * 0.1, cz + h * 0.5),
                     (cx - h * 0.3, cz + h * 0.75), (cx - h, cz + h * 0.75)], (214, 160, 40))
    c.on_y(y + 0.2, sq(cx - h, cx + h, cz - h * 0.8, cz + h * 0.3), YELLOW)


def g_terminal(c, y, cx, cz, h):
    c.on_y(y + 0.1, sq(cx - h, cx + h, cz - h * 0.8, cz + h * 0.8), (30, 32, 40))
    c.line([(cx - h * 0.7, y + 0.2, cz + h * 0.4), (cx - h * 0.3, y + 0.2, cz + h * 0.1), (cx - h * 0.7, y + 0.2, cz - h * 0.2)],
           LCD_ON, h * 0.16)
    c.on_y(y + 0.2, sq(cx - h * 0.15, cx + h * 0.5, cz - h * 0.45, cz - h * 0.3), LCD_ON, edge=False)


def g_document(c, y, cx, cz, h):
    c.on_y(y + 0.1, [(cx - h * 0.75, cz - h), (cx + h * 0.75, cz - h), (cx + h * 0.75, cz + h * 0.55),
                     (cx + h * 0.3, cz + h), (cx - h * 0.75, cz + h)], WHITE)
    for k in range(4):
        z = cz + h * 0.45 - k * h * 0.38
        c.on_y(y + 0.2, sq(cx - h * 0.5, cx + h * 0.45, z - h * 0.07, z + h * 0.07), (150, 150, 160), edge=False)


def g_envelope(c, y, cx, cz, h):
    c.on_y(y + 0.1, sq(cx - h, cx + h, cz - h * 0.7, cz + h * 0.7), WHITE)
    c.line([(cx - h * 0.9, y + 0.2, cz + h * 0.6), (cx, y + 0.2, cz - h * 0.05), (cx + h * 0.9, y + 0.2, cz + h * 0.6)],
           (120, 120, 130), h * 0.15)


def button(c, x0, x1, y, z0, z1, glyph, d=4):
    c.box(x0, x1, y, y + d, z0, z1, PLASTIC_L)
    glyph(c, y + d, (x0 + x1) / 2, (z0 + z1) / 2, (min(x1 - x0, z1 - z0)) * 0.34)


def launcher(c):
    """OS/2's Launcher: a floating bar; the system buttons (Lockup, Find,
    Shut down, Window list) two by two on the left, big object buttons
    with their drawers' arrows above."""
    if c.small:                                                               # Lockup, Shut down; two big buttons
        c.box(-64, 70, -10, 6, 20, 84, PLASTIC)
        button(c, -58, -28, 6, 54, 80, g_padlock, 3)
        button(c, -58, -28, 6, 24, 50, g_power, 3)
        for x0, g in ((-22, g_folder), (24, g_terminal)):
            button(c, x0, x0 + 42, 6, 26, 78, g)
            cx = x0 + 21
            c.box(cx - 12, cx + 12, -6, 2, 84, 92, PLASTIC_L)
            c.on_y(2.1, [(cx - 8, 85), (cx + 8, 85), (cx, 91)], DARK, edge=False)
        return
    c.box(-96, 100, -10, 6, 20, 84, PLASTIC)
    for (x0, z0), g in zip(((-90, 54), (-64, 54), (-90, 26), (-64, 26)), (g_padlock, g_find, g_power, g_windows)):
        button(c, x0, x0 + 24, 6, z0, z0 + 24, g, 3)
    for x0, g in ((-32, g_folder), (12, g_terminal), (56, g_document)):
        button(c, x0, x0 + 38, 6, 28, 76, g)
        cx = x0 + 19
        c.box(cx - 10, cx + 10, -6, 2, 84, 90, PLASTIC_L)                    # drawer tab
        c.on_y(2.1, [(cx - 6, 85), (cx + 6, 85), (cx, 89.5)], DARK, edge=False)


def thebar(c):
    """TheBar: the bar along the screen's top - the desktop menu
    and window list buttons, the meters, messages, the clock, Lockup and
    Shut down - over the desktop it serves."""
    if c.small:                                                               # a deep bar: menu button, meters, clock
        c.box(-70, 70, -8, 4, 30, 80, PLASTIC)
        c.on_y(4.1, sq(-64, 64, 36, 80), TEAL)
        c.box(-74, 74, -10, 14, 80, 124, PLASTIC_L)
        c.on_y(14.1, sq(-68, -44, 86, 118), TEAL)
        c.on_y(14.2, sq(-62, -54, 100, 110), YELLOW, edge=False)
        c.on_y(14.1, sq(-38, -6, 86, 118), LCD)
        for k, hgt in enumerate((22, 12, 26)):
            c.on_y(14.2, sq(-35 + k * 10, -28 + k * 10, 89, 89 + hgt), YELLOW if hgt > 20 else LCD_ON, edge=False)
        c.on_y(14.1, sq(2, 68, 86, 118), LCD)
        for x in (7, 21, 41, 55):
            c.on_y(14.2, sq(x, x + 9, 91, 113), LCD_ON, edge=False)
        return
    c.box(-94, 94, -8, 4, 16, 86, PLASTIC)
    c.on_y(4.1, sq(-88, 88, 22, 86), TEAL)
    for x, z, col in ((-80, 62, YELLOW), (-80, 36, WHITE)):
        c.on_y(4.2, sq(x, x + 14, z, z + 12), col)
    c.box(-100, 100, -10, 14, 86, 118, PLASTIC_L)
    y = 14
    button(c, -96, -74, y, 90, 114, lambda c, y, cx, cz, h: (c.on_y(y + 0.1, sq(cx - h, cx + h, cz - h * 0.8, cz + h * 0.8), TEAL),
                                                              c.on_y(y + 0.2, sq(cx - h * 0.6, cx - h * 0.1, cz + h * 0.1, cz + h * 0.5), YELLOW, edge=False)), 2)
    button(c, -70, -48, y, 90, 114, g_windows, 2)
    c.on_y(y + 0.1, sq(-42, -10, 91, 113), LCD)                               # meters
    for k, hgt in enumerate((16, 9, 19, 6)):
        x = -39 + k * 7.5
        c.on_y(y + 0.2, sq(x, x + 5, 93, 93 + hgt), LCD_ON if hgt < 15 else YELLOW, edge=False)
    g_envelope(c, y, 6, 102, 11)
    c.on_y(y + 0.1, sq(22, 62, 92, 112), LCD)                                 # clock
    for x in (25, 33, 45, 53):
        c.on_y(y + 0.2, sq(x, x + 6, 95, 109), LCD_ON, edge=False)
    for z in (98, 105):
        c.on_y(y + 0.2, sq(40, 42, z, z + 2), LCD_ON, edge=False)
    button(c, 66, 82, y, 92, 112, g_padlock, 2)
    button(c, 84, 98, y, 92, 112, g_power, 2)


def envelope(c, x0, x1, y, z0, z1, col):
    c.box(x0, x1, y - 3, y + 3, z0, z1, col)
    mx, mz = (x0 + x1) / 2, z0 + (z1 - z0) * 0.45
    c.line([(x0 + 2, y + 3.2, z1 - 2), (mx, y + 3.2, mz), (x1 - 2, y + 3.2, z1 - 2)], shade(col, 0.5)[:3], 3)
    return mx, mz


def messages(c):
    envelope(c, -44, 66, -32, 16, 88, PAPER_Y)
    mx, mz = envelope(c, -64, 48, 0, 0, 74, PAPER)
    c.on_y(3.3, circ(mx, mz, 9, 16), RED)


def folder3d(c, x, y, z, w=34, h=26, d=6):
    """A folder standing up, facing lower left."""
    c.box(x, x + w * 0.45, y, y + d, z + h, z + h + 5, (214, 160, 40))       # tab
    c.box(x, x + w, y, y + d, z, z + h, YELLOW)


def dashed_rect(c, z, x0, x1, y0, y1, col, dash=7, w=2.5):
    for x in range(int(x0), int(x1), dash * 2):
        for yy in (y0, y1 - w):
            c.on_z(z, rect(x, min(x + dash, x1), yy, yy + w), col, edge=False)
    for y in range(int(y0), int(y1), dash * 2):
        for xx in (x0, x1 - w):
            c.on_z(z, rect(xx, xx + w, y, min(y + dash, y1)), col, edge=False)


def restore_desktop(c):
    """Restore Desktop: the desktop with its default objects, and the
    arrow turning back round it (back to how it was)."""
    if c.small and c.size < 48:                                               # the arrow alone, bold
        ring = ring_arrow(0, 55, 48, 70, 80, 380, 40)
        c.on_y(-6, ring, shade(GREEN, 0.5), edge=False)
        c.on_y(0, ring, GREEN)
        return
    c.box(-56, 56, -8, 0, 10, 100, PLASTIC)                                   # the desktop, standing
    c.on_y(0.1, sq(-50, 50, 16, 94), TEAL)
    if c.small:                                                               # 48: one big folder, a bolder arrow
        g_folder(c, 0.2, 0, 55, 26)
        ring = ring_arrow(0, 55, 58, 74, 80, 380, 40)
        c.on_y(12, ring, shade(GREEN, 0.5), edge=False)
        c.on_y(16, ring, GREEN)
        return
    g_folder(c, 0.2, -30, 74, 11)                                             # its default objects
    c.on_y(0.3, sq(-38, -22, 36, 54), (176, 180, 188))                        # Trash Can
    c.on_y(0.4, sq(-36, -24, 52, 56), PLASTIC_D, edge=False)
    c.on_y(0.3, sq(4, 22, 66, 82), PLASTIC_L)                                 # Computer
    c.on_y(0.4, sq(7, 19, 70, 80), SCREEN, edge=False)
    g_document(c, 0.2, 13, 44, 10)
    ring = ring_arrow(0, 55, 62, 71, 80, 380, 48)                             # back, round it
    c.on_y(12, ring, shade(GREEN, 0.5), edge=False)
    c.on_y(16, ring, GREEN)


def minwin_viewer(c):
    c.box(-70, 70, -50, 50, 0, 8, PLASTIC)
    for x0, y0 in (((-58, -20), (-34, 18)) if c.small else ((-62, -34), (-46, -6), (-30, 22))):
        c.box(x0, x0 + 96, y0 - 3, y0 + 3, 8, 84, PLASTIC_L)
        c.on_y(y0 + 3.1, sq(x0 + 5, x0 + 91, 13, 66), WHITE)
        c.on_y(y0 + 3.1, sq(x0 + 5, x0 + 91, 68, 79), BLUE)
        c.on_y(y0 + 3.2, sq(x0 + 77, x0 + 87, 70, 77), PLASTIC_L, edge=False)


QMARK = [".###.",
         "#...#",
         "....#",
         "...#.",
         "..#..",
         ".....",
         "..#.."]


def drive_missing(c):
    c.box(-62, 62, -38, 38, 0, 32, (186, 188, 194))
    for x in range(-50, -10, 9):
        c.on_y(38.1, sq(x, x + 4, 8, 24), PLASTIC_D, edge=False)
    c.on_y(38.1, circ(46, 16, 5, 12), (120, 124, 130))
    vox = [(col, row) for row, line in enumerate(QMARK) for col, ch in enumerate(line) if ch == "#"]
    for col, row in sorted(vox, key=lambda v: (v[0], -v[1])):
        x, z = -25 + col * 10, 48 + (len(QMARK) - 1 - row) * 10
        c.box(x, x + 10, -5, 5, z, z + 10, BLUE)


SET_A = [("mouse", "Mouse", mouse), ("sound", "Sound", sound), ("scheme-palette", "Scheme Palette", scheme_palette),
         ("system", "System", system), ("launcher", "Launcher", launcher), ("thebar", "TheBar", thebar),
         ("messages", "Messages", messages), ("restore-desktop", "Restore Desktop", restore_desktop),
         ("minwin-viewer", "Minimized Window Viewer", minwin_viewer), ("drive-missing", "Drive (not present)", drive_missing),
         ("screens", "Screens", screens),
         ("terminal", "Terminal", terminal), ("terminal-colours", "Terminal (colours)", terminal_colours),
         ("terminal-monitor", "Terminal (monitor)", terminal_monitor)]


# ------------------------------------------------------------- set B: folders

FOLD = YELLOW
FX0, FX1 = -76, 32           # the folder spans x; its emblem stands to the right of FX1
YB, YF, TH = -10, -2, 2      # back's y, front's y, the sheet's thickness


def folder(c, opened=False, emblem=None):
    """A folder: one sheet folded at the bottom - the back with its tab, the
    front joined to it by the fold - papers between. Opened, the front
    swings down toward the viewer (OS/2: the folder's window is open).
    An emblem (a special folder's) stands at the lower right."""
    HB, HF, TAB = 80, 66, 9
    x0, x1 = FX0, FX1
    back = [(x0, 0), (x1, 0), (x1, HB), (x0 + 44, HB), (x0 + 40, HB + TAB), (x0, HB + TAB)]
    c.plate(back, (0, YB, 0), (1, 0, 0), (0, 0, 1), (0, 1, 0), TH, FOLD)
    c.plate(rect(x0, x1, YB, YF + TH), (0, 0, 0), (1, 0, 0), (0, 1, 0), (0, 0, 1), TH, FOLD)   # the fold
    for k, (dx0, dx1, h, col) in enumerate(((6, -10, HB - 6, WHITE), (12, -4, HB - 12, PAPER))):
        c.plate(rect(x0 + dx0, x1 + dx1, 0, h), (0, YB + TH + 1.5 + k * 2, TH), (1, 0, 0), (0, 0, 1), (0, 1, 0), 1, col)
    a = math.radians(62 if opened else 0)
    W, N = (0, math.sin(a), math.cos(a)), (0, math.cos(a), -math.sin(a))
    c.plate(rect(x0, x1, 0, HF), (0, YF, 0), (1, 0, 0), W, N, TH, FOLD)
    if emblem:
        if c.small:
            c.at(FX1 - 30, 8, 0, 1.5)
        else:
            c.at(FX1 - 4, 4)
        emblem(c)
        c.at(0, 0)


def slab_y(c, y, depth, pts, col):
    """A flat shape with some thickness, standing on the face y."""
    for k in range(int(depth)):
        c.on_y(y - depth + k, pts, shade(col, 0.55), edge=False)
    c.on_y(y, pts, col)


# emblems: drawn about x 0..62, y 0..42, standing on the floor

def e_templates(c):
    """OS/2's template pad: sheets, the top one lined, a red binding."""
    for k in range(4):
        c.box(4 - k * 2, 52 - k * 2, 10 + k * 3, 12 + k * 3, 0, 52 - k, WHITE if k % 2 else PAPER)
    for z in (38, 28, 18):
        c.on_y(21.1, sq(4, 36, z, z + 3), PLASTIC_D, edge=False)
    c.box(-4, 50, 8, 22, 52, 60, RED)


def e_startup(c):
    slab_y(c, 24, 7, circ(28, 30, 28, 32), GREEN)
    c.on_y(24.2, [(17, 14), (17, 46), (45, 30)], WHITE)


def e_home(c):
    x0, x1, y0, y1, h = 4, 58, 2, 40, 32
    c.box(x0, x1, y0, y1, 0, h, PAPER)
    yr, zr = (y0 + y1) / 2, h + 24
    c.face([(x1, y0, h), (x1, y1, h), (x1, yr, zr)], shade(PAPER, RIGHT))
    c.face([(x0 - 4, y1 + 5, h - 4), (x1 + 4, y1 + 5, h - 4), (x1 + 4, yr, zr + 1), (x0 - 4, yr, zr + 1)], shade(RED, 0.95))
    c.face([(x1 + 4, y1 + 5, h - 4), (x1 + 4, yr, zr + 1), (x1 + 4, yr, zr - 4), (x1 + 4, y1 + 5, h - 9)], shade(RED, 0.5))
    c.on_y(y1 + 0.1, sq(14, 26, 0, 20), (130, 84, 48))
    c.on_y(y1 + 0.1, sq(36, 50, 12, 24), SCREEN_L)


def e_drives(c):
    for z in (0, 20):
        c.box(-2, 62, 8, 42, z, z + 18, (186, 188, 194))
        for x in range(4, 30, 7):
            c.on_y(42.1, sq(x, x + 3, z + 5, z + 13), PLASTIC_D, edge=False)
        c.on_y(42.1, circ(52, z + 9, 3.5, 10), LCD_ON, edge=False)


def e_programs(c):
    for (x, y, z), col in (((26, 4, 0), BLUE), ((26, 4, 22), RED), ((0, 26, 0), GREEN), ((34, 30, 0), PURPLE)):
        c.box(x, x + 22, y, y + 22, z, z + 22, col)
        c.on_y(y + 22.2, sq(x + 4, x + 18, z + 14, z + 18), WHITE, edge=False)


def globe(c, cx, cy, z0, r):
    """A globe standing at (cx, cy, z0): blue, its lines lighter."""
    n = 12
    for k in range(n):   # slices up its height, round as a sphere
        a0, a1 = math.pi * k / n, math.pi * (k + 1) / n
        rr = r * math.sin((a0 + a1) / 2)
        c.prism(ellipse(cx, cy, rr, rr, 28), z0 + r - r * math.cos(a0), r * (math.cos(a0) - math.cos(a1)) + 0.01, BLUE, edges=False)
    lt = (150, 190, 250)
    for lat in (-0.5, 0, 0.5):   # parallels, on its near side
        z = z0 + r + r * lat
        rr = r * math.sqrt(1 - lat * lat) * 1.02
        c.line([(cx + rr * math.cos(math.radians(a)), cy + rr * math.sin(math.radians(a)), z) for a in range(-20, 200, 10)], lt, 3)
    for lon in (45, 90, 135):    # meridians
        rad = math.radians(lon)
        c.line([(cx + r * 1.02 * math.sin(math.radians(t)) * math.cos(rad), cy + r * 1.02 * math.sin(math.radians(t)) * math.sin(rad),
                 z0 + r - r * 1.02 * math.cos(math.radians(t))) for t in range(0, 181, 15)], lt, 3)


def e_network(c):
    """Network: a globe."""
    globe(c, 30, 24, 0, 26)


FOLDERS = [("folder", "Folder", None), ("templates", "Templates", e_templates), ("startup", "Startup", e_startup),
           ("home", "Home", e_home), ("drives", "Drives", e_drives), ("programs", "Programs", e_programs),
           ("network", "Network", e_network)]
SET_B = [entry for name, title, e in FOLDERS
         for entry in ((name, title, lambda c, e=e: folder(c, False, e)),
                       (name + "-open", title + " (open)", lambda c, e=e: folder(c, True, e)))]


# ---------------------------------------------------------- set C: data files

PX0, PX1, PH, EAR = -60, 24, 112, 20     # the page: x span, height, turned corner
PY = 0                                   # its face is at y = PY + 2


def page(c, emblem=None, content=None, paper=WHITE):
    """A data file: a page standing, facing lower left, its top right
    corner turned down; what it holds drawn on it, or an emblem (its
    kind's) standing at the lower right, as the folders' do."""
    pts = [(PX0, 0), (PX1, 0), (PX1, PH - EAR), (PX1 - EAR, PH), (PX0, PH)]
    c.plate(pts, (0, PY, 0), (1, 0, 0), (0, 0, 1), (0, 1, 0), 2, paper)
    c.on_y(PY + 2.1, [(PX1 - EAR, PH), (PX1 - EAR, PH - EAR), (PX1, PH - EAR)], shade(paper, 0.72))
    if content:
        content(c, PY + 2.2)
    if emblem:
        if c.small:
            c.at(PX1 - 30, 8, 0, 1.5)
        else:
            c.at(PX1 - 6, 6)
        emblem(c)
        c.at(0, 0)


def bar(c, y, x0, x1, z, w, col):
    c.on_y(y, sq(x0, x1, z - w / 2, z + w / 2), col, edge=False)


def lines(c, y, z0, z1, step, w, col, widths=(1, .9, .96, .7, 1, .85, .6), x0=PX0 + 9, x1=PX1 - 9):
    z, i = z1, 0
    while z >= z0:
        bar(c, y, x0, x0 + (x1 - x0) * widths[i % len(widths)], z, w, col)
        z -= step
        i += 1


GREYTEXT = (96, 96, 108)


def c_data(c, y):
    for r, z in enumerate((84, 66, 48, 30)):                                  # bits
        for k in range(5):
            if (r * 3 + k) % 4 != 1:
                bar(c, y, PX0 + 10 + k * 13, PX0 + 19 + k * 13, z, 8 if c.small else 5, PLASTIC_D)


def c_text(c, y):
    if c.small:
        lines(c, y, 14, 92, 15, 7, GREYTEXT)
    else:
        lines(c, y, 12, 96, 9, 3.5, GREYTEXT, x1=PX1 - 9 if True else 0)


def c_document(c, y):
    bar(c, y, PX0 + 9, PX0 + 54, 94, 8, BLUE)                                 # heading
    c.on_y(y, sq(PX0 + 9, PX0 + 38, 46, 80), SCREEN_L)                       # a picture
    c.on_y(y + 0.1, [(PX0 + 9, 46), (PX0 + 38, 46), (PX0 + 38, 56), (PX0 + 26, 66), (PX0 + 9, 52)], GREEN, edge=False)
    if c.small:
        lines(c, y, 16, 34, 16, 7, GREYTEXT)
    else:
        lines(c, y, 50, 78, 9, 3.5, GREYTEXT, x0=PX0 + 44)
        lines(c, y, 12, 38, 9, 3.5, GREYTEXT)


def c_spreadsheet(c, y):
    x0, x1, z0, z1 = PX0 + 8, PX1 - 8, 12, 96
    rows, cols = (5, 3) if c.small else (8, 4)
    rh, cw = (z1 - z0) / rows, (x1 - x0) / cols
    c.on_y(y, sq(x0, x1, z1 - rh, z1), GREEN)                                 # header row
    c.on_y(y, sq(x0, x0 + cw, z0, z1 - rh), (200, 236, 200))                  # first column
    w = 3 if c.small else 1.6
    for r in range(rows + 1):
        bar(c, y + 0.1, x0, x1, z0 + r * rh, w, (90, 130, 90))
    for k in range(cols + 1):
        c.on_y(y + 0.1, sq(x0 + k * cw - w / 2, x0 + k * cw + w / 2, z0, z1), (90, 130, 90), edge=False)


def c_presentation(c, y):
    c.on_y(y, sq(PX0 + 8, PX1 - 8, 82, 98), (232, 120, 40))                   # title
    base = 20
    for k, (h, col) in enumerate(((26, BLUE), (44, RED), (34, GREEN))):
        x = PX0 + 12 + k * 20
        c.on_y(y, sq(x, x + 14, base, base + h), col)
    bar(c, y + 0.1, PX0 + 8, PX1 - 8, base - 1, 3, DARK)


def c_image(c, y):
    x0, x1, z0, z1 = PX0 + 7, PX1 - 7, 14, 96
    c.on_y(y, sq(x0, x1, z0, z1), (120, 180, 240))                            # sky
    c.on_y(y + 0.1, circ(x1 - 20, z1 - 20, 9 if not c.small else 12, 16), YELLOW, edge=False)
    c.on_y(y + 0.1, [(x0, z0 + 28), (x0 + 26, z0 + 60), (x0 + 48, z0 + 30), (x0 + 48, z0), (x0, z0)], (130, 130, 150), edge=False)
    c.on_y(y + 0.2, [(x0, z0 + 22), (x0 + 30, z0 + 34), (x1, z0 + 20), (x1, z0), (x0, z0)], GREEN, edge=False)


def c_code(c, y):
    cols = (PURPLE, BLUE, GREEN, (232, 120, 40), BLUE, PURPLE)
    if c.small:
        spec = [(0, .7), (1, .8), (1, .6), (0, .3)]
        step, w, z = 20, 8, 90
    else:
        spec = [(0, .6), (1, .7), (2, .55), (2, .45), (1, .3), (1, .65), (2, .5), (0, .25)]
        step, w, z = 10, 4, 94
    for i, (ind, l) in enumerate(spec):
        x0 = PX0 + 9 + ind * 10
        bar(c, y, x0, x0 + (PX1 - PX0 - 18) * l, z - i * step, w, cols[i % len(cols)])


def c_font(c, y):
    """"Aa": a capital and a small a."""
    w = 11 if c.small else 8
    c.line([(PX0 + 8, y, 16), (PX0 + 27, y, 96), (PX0 + 46, y, 16)], DARK, w)          # A
    c.line([(PX0 + 16, y, 44), (PX0 + 38, y, 44)], DARK, w * 0.8)
    def arc(cx, cz, rx, rz, a0, a1):
        return [(cx + rx * math.cos(math.radians(a)), y, cz + rz * math.sin(math.radians(a))) for a in range(a0, a1 + 1, 15)]
    sx = PX0 + 72                                                                        # a: stem, hook, bowl
    c.line([(sx, y, 16), (sx, y, 48)] + arc(sx - 11, 48, 11, 10, 0, 160), DARK, w * 0.85)
    c.line(arc(sx - 11, 28, 11, 11, 0, 360), DARK, w * 0.85)


def c_archive(c, y):
    cx = (PX0 + PX1) / 2                                                       # a zipper down the page
    c.on_y(y, sq(cx - 7, cx + 7, 0, PH - 2), PLASTIC_D)
    step = 14 if c.small else 8
    for k, z in enumerate(range(4, PH - 6, step)):
        dx = -1 if k % 2 else 1
        c.on_y(y + 0.1, sq(cx - 6 + dx * 2, cx + 6 + dx * 2, z, z + step / 2), (120, 120, 130), edge=False)
    c.on_y(y + 0.2, sq(cx - 9, cx + 9, 26, 48), (190, 160, 60))               # the pull
    c.on_y(y + 0.3, sq(cx - 4, cx + 4, 30, 40), DARK, edge=False)


def e_audio(c):
    c.at(c.tx + 8, c.ty + 18, 0, c.sc * 1.2)
    note(c, 0, 0, 6, True, BLUE)


def e_video(c):
    """A clapperboard."""
    c.box(0, 60, 14, 22, 0, 40, DARK)
    c.on_y(22.1, sq(6, 54, 6, 30), (70, 70, 80))
    for k in range(4):
        x = 4 + k * 15
        c.on_y(22.2, [(x, 41), (x + 8, 41), (x + 14, 50), (x + 6, 50)], WHITE, edge=False)
    c.box(0, 60, 14, 22, 41, 50, DARK)
    for k in range(4):
        x = 2 + k * 15
        c.on_y(22.1, [(x, 41), (x + 7, 41), (x + 12, 50), (x + 5, 50)], WHITE, edge=False)


def e_package(c):
    """A cardboard box, taped."""
    BOX = (196, 150, 96)
    c.box(0, 56, 4, 44, 0, 40, BOX)
    c.on_z(40.1, rect(22, 34, 4, 44), (230, 200, 150), edge=False)            # tape
    c.on_y(44.1, sq(22, 34, 26, 40), (230, 200, 150), edge=False)
    c.on_y(44.1, sq(6, 18, 8, 18), WHITE)                                    # its label


def e_script(c):
    c.box(0, 58, 10, 16, 0, 44, (70, 70, 80))
    g_terminal(c, 16, 29, 22, 22)


def e_disc(c):
    slab_y(c, 30, 3, circ(30, 32, 32, 36), (200, 204, 214))
    c.line([(30 + 24 * math.cos(math.radians(a)), 30.1, 32 + 24 * math.sin(math.radians(a))) for a in range(200, 291, 10)], (150, 170, 230), 6)
    c.line([(30 + 24 * math.cos(math.radians(a)), 30.1, 32 + 24 * math.sin(math.radians(a))) for a in range(20, 111, 10)], (230, 170, 210), 6)
    c.on_y(30.2, circ(30, 32, 10, 16), PLASTIC_D)
    c.on_y(30.3, circ(30, 32, 4, 10), (40, 40, 48), edge=False)


def e_lines(c, y):
    lines(c, y, 30, 96, 12, 3.5, (190, 190, 198))


SET_C = [("file-data", "Data file", lambda c: page(c, content=c_data)),
         ("file-text", "Text", lambda c: page(c, content=c_text)),
         ("file-document", "Document", lambda c: page(c, content=c_document)),
         ("file-spreadsheet", "Spreadsheet", lambda c: page(c, content=c_spreadsheet)),
         ("file-presentation", "Presentation", lambda c: page(c, content=c_presentation)),
         ("file-image", "Image", lambda c: page(c, content=c_image)),
         ("file-code", "Source code", lambda c: page(c, content=c_code)),
         ("file-font", "Font", lambda c: page(c, content=c_font)),
         ("file-archive", "Archive", lambda c: page(c, content=c_archive)),
         ("file-audio", "Audio", lambda c: page(c, e_audio, e_lines)),
         ("file-video", "Video", lambda c: page(c, e_video, e_lines)),
         ("file-package", "Package", lambda c: page(c, e_package, e_lines)),
         ("file-script", "Script", lambda c: page(c, e_script, e_lines)),
         ("file-disc-image", "Disc image", lambda c: page(c, e_disc, e_lines))]


# --------------------------------------------------- set D: the basic kinds

def program(c):
    """A program (one with no icon of its own): its window - title bar,
    menu bar, a toolbar, its work."""
    x0, x1, z0, z1, y = -66, 56, 0, 104, 0
    c.box(x0, x1, y - 6, y, z0, z1, PLASTIC_L)
    c.on_y(y + 0.1, sq(x0 + 4, x1 - 4, z1 - 16, z1 - 4), (30, 40, 140))           # title bar
    for k in range(3):
        bx = x1 - 16 - k * 13
        c.on_y(y + 0.2, sq(bx, bx + 10, z1 - 13, z1 - 7), PLASTIC_L, edge=False)
    c.on_y(y + 0.1, sq(x0 + 4, x1 - 4, z0 + 4, z1 - 18), WHITE)                   # its work
    if c.small:
        for k, col in enumerate((RED, YELLOW, GREEN)):
            c.on_y(y + 0.2, sq(x0 + 12 + k * 26, x0 + 32 + k * 26, z1 - 44, z1 - 26), col)
        bar(c, y + 0.2, x0 + 12, x1 - 20, 38, 8, PLASTIC_D)
        return
    for k in range(4):                                                             # menu bar
        bar(c, y + 0.2, x0 + 10 + k * 22, x0 + 26 + k * 22, z1 - 23, 3.5, GREYTEXT)
    c.on_y(y + 0.1, sq(x0 + 4, x1 - 4, z1 - 42, z1 - 28), PLASTIC)                # toolbar
    for k, col in enumerate((RED, YELLOW, GREEN, BLUE)):
        c.on_y(y + 0.2, sq(x0 + 9 + k * 14, x0 + 19 + k * 14, z1 - 40, z1 - 30), col)
    lines(c, y + 0.2, 14, 54, 10, 3.5, (170, 170, 180), x0=x0 + 10, x1=x1 - 10)


def program_text(c):
    """A text-mode program: a terminal window, its prompt."""
    x0, x1, z0, z1, y = -66, 56, 0, 104, 0
    c.box(x0, x1, y - 6, y, z0, z1, PLASTIC_L)
    c.on_y(y + 0.1, sq(x0 + 4, x1 - 4, z1 - 16, z1 - 4), (30, 40, 140))
    c.on_y(y + 0.1, sq(x0 + 4, x1 - 4, z0 + 4, z1 - 18), (24, 26, 32))
    w = 9 if c.small else 5
    c.line([(x0 + 14, y + 0.2, 78), (x0 + 30, y + 0.2, 66), (x0 + 14, y + 0.2, 54)], LCD_ON, w)
    c.on_y(y + 0.2, sq(x0 + 38, x0 + 62, 52, 52 + w), LCD_ON, edge=False)
    if not c.small:
        for z, l in ((34, 60), (22, 40)):
            bar(c, y + 0.2, x0 + 14, x0 + 14 + l, z, 3.5, (60, 150, 80))


def abstract_object(c):
    """An object of no kind Objectspace draws: a cube, its faces lettered by light."""
    c.box(-40, 40, -40, 40, 0, 80, (120, 150, 210))
    c.on_z(80.1, rect(-26, 26, -26, 26), shade((120, 150, 210), 1.1), edge=False)


def link_mark(c):
    """The mark a link (or a shadow, if wanted) wears at its lower left:
    a white tile, a curved arrow out of it."""
    c.box(-40, 40, -4, 4, 0, 80, WHITE)
    arrow = ring_arrow(2, 14, 20, 40 if c.small else 34, 182, 98, 20)            # up and over, to the right
    c.on_y(4.1, arrow, BLUE)


SET_D = [("program", "Program", program), ("program-text", "Text-mode program", program_text),
         ("object", "Object", abstract_object), ("link-mark", "Link mark", link_mark)]


# -------------------------------------- set E: Objectspace's own icons, redrawn

def computer(c):
    """Computer: a monitor showing the desktop (System is the whole
    machine: case, monitor, keyboard)."""
    c.box(-40, 40, -30, 6, 0, 7, PLASTIC_D)                                   # base, neck
    c.box(-9, 9, -22, -8, 7, 34, PLASTIC_D)
    c.box(-46, 46, -48, -14, 44, 104, PLASTIC_D)                              # back
    c.box(-64, 64, -14, -2, 30, 118, PLASTIC)                                 # bezel
    c.on_y(-1.9, sq(-56, 56, 38, 110), TEAL)
    if c.small:
        c.on_y(-1.8, sq(-46, -26, 82, 100), YELLOW, edge=False)
        c.on_y(-1.8, sq(-46, -26, 50, 70), WHITE, edge=False)
    else:
        for z, col in ((92, YELLOW), (70, WHITE), (48, YELLOW)):
            c.on_y(-1.8, sq(-48, -36, z, z + 10), col, edge=False)
        c.on_y(-1.8, sq(-56, 56, 104, 110), PLASTIC_L, edge=False)
    c.on_y(-1.9, circ(54, 34, 3, 8), LCD_ON, edge=False)


CAN, CAN_D = (176, 180, 188), (130, 134, 142)


def can_body(c, r0=28, r1=36, h=84):
    """A can wider at the top: stacked rings, ribs down its front."""
    n = 10
    for i in range(n):
        r = r0 + (r1 - r0) * i / n
        c.prism(ellipse(0, 0, r, r, 32), h * i / n, h / n + 0.01, CAN, edges=False)
    for a in (20, 50, 80):                                                    # ribs
        rad = math.radians(a)
        c.line([(r0 * math.cos(rad) * 1.02, r0 * math.sin(rad) * 1.02, 6),
                (r1 * math.cos(rad) * 1.02, r1 * math.sin(rad) * 1.02, h - 8)], CAN_D, 4)
    c.on_z(h + 0.1, ellipse(0, 0, r1 - 4, r1 - 4, 32), shade(CAN, 0.42), edge=False)   # its dark inside


def trash_empty(c):
    can_body(c)
    c.prism(ellipse(0, 0, 40, 40, 32), 84, 6, CAN)                            # the lid, on
    c.box(-12, 12, -4, 4, 90, 98, CAN_D)                                      # its handle


def trash_full(c):
    """Full: the lid leaning on it behind, crumpled paper heaped above the rim."""
    t = math.radians(14)                                                       # the lid, on its edge, leaning back
    c.plate(ccw(circ(0, 0, 38, 32)), (30, -42, 46), (1, 0, 0), (0, -math.sin(t), math.cos(t)), (0, math.cos(t), math.sin(t)), 5, CAN)
    W, N = (0, -math.sin(t), math.cos(t)), (0, math.cos(t), math.sin(t))
    c.plate(rect(-12, 12, -3, 3), (30 + 0, -42 + 5 * N[1], 46 + 5 * N[2]), (1, 0, 0), W, N, 6, CAN_D)   # its handle
    can_body(c)
    balls = [(-14, -12, 13), (12, -14, 12), (-2, 12, 14), (18, 10, 10), (2, -2, 13)]
    for x, y, r in sorted(balls, key=lambda b: b[0] + b[1]):
        c.dome(lambda d, x=x, y=y, r=r: ellipse(x, y, max(2, r - d), max(2, r - d), 12), 80, r * 1.4, WHITE, r, 6)


def lamp(c, y, x, z, on, r=5):
    c.on_y(y, circ(x, z, r * 2 if c.small else r, 12), LCD_ON if on else (110, 112, 118))


def d_disk(c, on, root=False):
    c.box(-64, 64, -36, 36, 0, 32, (186, 188, 194))
    for x in range(-52, -12, 9):
        c.on_y(36.1, sq(x, x + 4, 8, 24), PLASTIC_D, edge=False)
    if root:                                                                   # the system's: a blue slash
        c.on_z(32.1, [(-10, -26), (4, -26), (18, 26), (4, 26)], BLUE)
    lamp(c, 36.2, 48, 16, on, 6)


LED_OFF = (40, 78, 48)


def net_led(c, on):
    """A share's state (0.8, the owner's): a big green LED on its front, lit
    while connected (logged in), dark green when not."""
    r = 13 if c.small else 9
    c.on_y(36.2, circ(44, 16, r + 3, 20), DARK, edge=False)                  # its bezel
    c.on_y(36.3, circ(44, 16, r, 20), LCD_ON if on else LED_OFF, edge=False)
    if on:                                                                     # its shine
        c.on_y(36.4, circ(44 - r * 0.35, 16 + r * 0.35, r * 0.35, 10), (220, 255, 226), edge=False)


def net_key(c):
    """Its password remembered (0.8, the owner's): a gold key lying on the
    top, at the right."""
    s = 1.2 if c.small else 1.0
    bx, by = (38, -22) if c.small else (40, -8)                                # the bow (small: back, clear of the LED)
    c.prism(ellipse(bx, by, 13 * s, 13 * s, 16), 32, 5, YELLOW)
    c.on_z(37.1, ellipse(bx, by, 5 * s, 5 * s, 12), (186, 188, 194), edge=False)
    c.prism(rect(bx - 3.5 * s, bx + 3.5 * s, by + 11 * s, by + 40 * s), 32, 5, YELLOW)   # the shaft
    c.prism(rect(bx + 3 * s, bx + 11 * s, by + 28 * s, by + 33 * s), 32, 5, YELLOW)     # the bit
    c.prism(rect(bx + 3 * s, bx + 9 * s, by + 35 * s, by + 40 * s), 32, 5, YELLOW)


def d_net(c, on, plus=False, key=False):
    """A network share: a disk with a globe on it (Connect to a share: a
    green plus beside the globe); its LED lit while connected, a key on it
    when its password is remembered."""
    c.box(-64, 64, -36, 36, 0, 32, (186, 188, 194))
    for x in range(-52, -12, 9):
        c.on_y(36.1, sq(x, x + 4, 8, 24), PLASTIC_D, edge=False)
    if plus: lamp(c, 36.2, 48, 16, on, 6)
    else: net_led(c, on)
    globe(c, -8 if plus or key else 0, -4, 32, 26 if c.small else 24)
    if key: net_key(c)
    if plus:
        pl = [(-5, -16), (5, -16), (5, -5), (16, -5), (16, 5), (5, 5), (5, 16), (-5, 16), (-5, 5), (-16, 5), (-16, -5), (-5, -5)]
        c.prism([(x + 44, y + 10) for x, y in pl], 32, 10, GREEN)


def d_usb(c, on):
    c.box(-58, 34, -20, 20, 0, 24, BLUE)                                      # the stick
    c.box(34, 70, -14, 14, 4, 20, (200, 204, 214))                            # its plug
    c.on_z(20.1, rect(46, 54, -8, -2), DARK, edge=False)
    c.on_z(20.1, rect(46, 54, 2, 8), DARK, edge=False)
    c.on_z(24.1, rect(-46, 20, -12, -6), SCREEN_L, edge=False)
    lamp(c, 20.2, -40, 12, on, 5)


def d_optical(c, on):
    c.box(-64, 64, -36, 36, 0, 26, (186, 188, 194))                           # the drive, its tray out
    c.box(-46, 46, 36, 70, 10, 16, PLASTIC_D)
    c.prism(ellipse(0, 54, 34, 34, 36), 16, 3, (210, 214, 224))               # the disc on it
    c.line([(28 * math.cos(math.radians(a)), 54 + 28 * math.sin(math.radians(a)), 19.2) for a in range(200, 300, 10)], (150, 170, 230), 5)
    c.line([(28 * math.cos(math.radians(a)), 54 + 28 * math.sin(math.radians(a)), 19.2) for a in range(20, 120, 10)], (230, 170, 210), 5)
    c.on_z(19.3, ellipse(0, 54, 7, 7, 12), PLASTIC_D, edge=False)
    lamp(c, 36.1, 50, 18, on, 4)


def d_sd(c, on):
    pts = [(-34, 0), (34, 0), (34, 86), (-18, 86), (-34, 70)]
    c.plate(pts, (0, 0, 0), (1, 0, 0), (0, 0, 1), (0, 1, 0), 5, BLUE)
    for x in range(-24, 30, 10):
        c.on_y(5.1, sq(x, x + 6, 66, 80), (230, 196, 70))
    c.on_y(5.1, sq(-24, 24, 14, 46), PLASTIC_L)                               # its label
    lamp(c, 5.2, 22, 6, on, 5)


def sys_lock(c):
    """Lockup: a padlock."""
    r = 22
    path = [(-r, 0, 52), (-r, 0, 70)] + [(r * math.cos(math.radians(a)), 0, 70 + r * math.sin(math.radians(a))) for a in range(180, -1, -12)] + [(r, 0, 52)]
    c.line(path, (120, 122, 130), 9)
    c.box(-38, 38, -14, 14, 0, 58, (214, 168, 40))
    c.on_y(14.1, circ(0, 34, 7, 12), DARK, edge=False)
    c.on_y(14.1, sq(-3, 3, 14, 32), DARK, edge=False)


def sys_find(c):
    """Find: a magnifying glass."""
    a = math.radians(-40)
    c.line([(18, 0, 30), (52, 0, -4)], DARK, 16)                               # the handle
    c.plate(ccw(circ(0, 52, 36, 32)), (0, 0, 0), (1, 0, 0), (0, 0, 1), (0, 1, 0), 8, (150, 152, 160))
    c.on_y(8.1, circ(0, 52, 26, 32), (176, 214, 250))
    c.on_y(8.2, [(-16, 62), (-6, 72), (-2, 68), (-12, 58)], WHITE, edge=False)


def sys_power(c):
    """Shut down: the power mark, standing."""
    r = 34
    arc = [(r * math.cos(math.radians(a)), 0, 40 + r * math.sin(math.radians(a))) for a in range(125, 416, 10)]
    c.line([(x, -5, z) for x, _, z in arc], shade(RED, 0.5)[:3], 12)
    c.line(arc, RED, 12)
    c.line([(0, -5, 84), (0, -5, 40)], shade(RED, 0.5)[:3], 12)
    c.line([(0, 0, 84), (0, 0, 40)], RED, 12)


def sys_windows(c):
    """Window list: windows, one behind another."""
    for x0, y0 in ((-50, -24), (-26, 14)):
        c.box(x0, x0 + 80, y0 - 4, y0, 0, 64, PLASTIC_L)
        c.on_y(y0 + 0.1, sq(x0 + 4, x0 + 76, 4, 50), WHITE)
        c.on_y(y0 + 0.1, sq(x0 + 4, x0 + 76, 52, 60), (30, 40, 140))


def sys_logoff(c):
    """Log off: a door, open, an arrow going out."""
    c.box(-40, 30, -10, -2, 0, 100, (150, 110, 70))                            # the frame
    c.on_y(-1.9, sq(-32, 22, 0, 92), (40, 40, 48))                             # the way out
    a = math.radians(55)                                                       # the door, swung open
    c.plate(rect(0, 54, 0, 92), (-32, -2, 0), (math.cos(a) * 1, math.sin(a), 0), (0, 0, 1), (-math.sin(a), math.cos(a), 0), 4, (196, 150, 96))
    shape = [(-60, 40), (-30, 40), (-30, 28), (-6, 50), (-30, 72), (-30, 60), (-60, 60)]
    c.on_y(30, [(x + 40, z) for x, z in shape], GREEN)


SET_E = [("computer", "Computer", computer), ("trash-empty", "Trash Can", trash_empty),
         ("trash-full", "Trash Can (full)", trash_full)]
for kind, title, fn in (("disk", "Disk", lambda c, on: d_disk(c, on)), ("root", "System disk", lambda c, on: d_disk(c, on, True)),
                        ("usb", "USB stick", d_usb), ("optical", "CD/DVD", d_optical), ("sd", "SD card", d_sd)):
    SET_E.append((f"drive-{kind}", title, lambda c, fn=fn: fn(c, True)))
    SET_E.append((f"drive-{kind}-off", title + " (not mounted)", lambda c, fn=fn: fn(c, False)))
SET_E += [("drive-net", "Network share", lambda c: d_net(c, True)), ("drive-net-off", "Network share (not connected)", lambda c: d_net(c, False)),
          ("drive-net-key", "Network share (password remembered)", lambda c: d_net(c, True, key=True)),
          ("drive-net-off-key", "Network share (not connected, password remembered)", lambda c: d_net(c, False, key=True)),
          ("net-connect", "Connect to a share", lambda c: d_net(c, True, True))]
SET_E += [("sys-lockup", "Lockup", sys_lock), ("sys-find", "Find", sys_find), ("sys-shutdown", "Shut down", sys_power),
          ("sys-windows", "Window list", sys_windows), ("sys-logoff", "Log off", sys_logoff)]


def render(fn, n, variant):
    rec = Canvas(256, variant, size=n)
    fn(rec)
    u0, v0, u1, v1 = rec.bbox
    room = 256 - 2 * 14
    s = min(room / (u1 - u0), room / (v1 - v0), 1.7)
    k = s * n / 256
    c = Canvas(n, variant, (k, n / 2 - (u0 + u1) / 2 * k, n / 2 - (v0 + v1) / 2 * k))
    fn(c)
    return c.finish()


def font(sz):
    try:
        return ImageFont.truetype("DejaVuSans.ttf", sz)
    except OSError:
        return ImageFont.load_default(sz)


def sheets(out, imgs, sizes, ICONS, tag):
    f, fb = font(14), font(18)
    big = [s for s in sizes if s >= 128]
    for variant in ("outline", "flat"):
        for s in big:   # the masters, 5 to a row
            cols, cell = (4 if tag == "B" else 5), s + 24
            sh = Image.new("RGBA", (cols * cell, 40 + -(-len(ICONS) // cols) * (cell + 24)), (196, 198, 202, 255))
            d = ImageDraw.Draw(sh)
            d.text((12, 10), f"Objectspace icons, set {tag} - {variant}, {s} px", fill=(20, 20, 20), font=fb)
            for i, (name, title, _) in enumerate(ICONS):
                x, y = (i % cols) * cell + 12, 40 + (i // cols) * (cell + 24)
                sh.alpha_composite(imgs[variant, name, s], (x, y))
                d.text((x, y + s + 2), title, fill=(20, 20, 20), font=f)
            sh.save(f"{out}/sheet-{variant}-{s}.png")
    small = [s for s in sizes if s < 128]
    if not small:
        return
    colw = [s + 10 for s in small]
    block = sum(colw) + 16
    bgs = [("light", (204, 204, 204, 255)), ("desktop teal", (0, 128, 128, 255)), ("dark", (48, 48, 52, 255))]
    rowh = max(small) + 10
    W, H = 190 + len(bgs) * 2 * block, 64 + len(ICONS) * rowh
    sh = Image.new("RGBA", (W, H), (236, 236, 236, 255))
    d = ImageDraw.Draw(sh)
    d.text((12, 8), "Desktop sizes " + "/".join(map(str, small)) + " - outline | flat, on three backgrounds", fill=(20, 20, 20), font=fb)
    for b, (bname, bg) in enumerate(bgs):
        for vi, variant in enumerate(("outline", "flat")):
            x0 = 190 + (b * 2 + vi) * block
            d.rectangle((x0, 40, x0 + block - 8, H - 4), fill=bg)
            d.text((x0 + 4, 42), f"{variant} / {bname}", fill=(255, 255, 255) if bname != "light" else (20, 20, 20), font=f)
            for i, (name, title, _) in enumerate(ICONS):
                x, y = x0 + 6, 62 + i * rowh
                for s, w in zip(small, colw):
                    sh.alpha_composite(imgs[variant, name, s], (x, y + (max(small) - s) // 2))
                    x += w
    for i, (name, title, _) in enumerate(ICONS):
        d.text((10, 62 + i * rowh + max(small) // 2 - 8), title, fill=(20, 20, 20), font=f)
    sh.save(f"{out}/sheet-small.png")


# ------------------------------------------------------------- set F: helper programs (0.9)

HEART = [".##..##.",
         "#rr##rr#",
         "#rrrrrr#",
         "#rrrrrr#",
         ".#rrrr#.",
         "..#rr#..",
         "...##...",
         "........"]
HEART_SMALL = ["##.##",
               "#r#r#",
               "#rrr#",
               ".#r#.",
               "..#.."]
PIXCOL = {"#": (40, 40, 48), "r": RED}


def pixel_board(c, x0=-66, x1=56, z0=0, z1=104, y=0, art=None):
    """The Icon Editor's canvas: a board, a picture in big pixels on a grid."""
    art = art or (HEART_SMALL if c.small else HEART)
    c.box(x0, x1, y - 6, y, z0, z1, PLASTIC_L)
    m = 8
    c.on_y(y + 0.1, sq(x0 + m, x1 - m, z0 + m, z1 - m), WHITE)
    n = len(art)
    cell = ((x1 - x0) - 2 * m - 8) / n
    cz = ((z1 - z0) - 2 * m - 8) / n
    for r, line in enumerate(art):
        for k, ch in enumerate(line):
            if ch == ".":
                continue
            ux, uz = x0 + m + 4 + k * cell, z1 - m - 4 - (r + 1) * cz
            c.on_y(y + 0.2, sq(ux, ux + cell, uz, uz + cz), PIXCOL[ch], edge=False)
    if not c.small:   # the grid
        for k in range(n + 1):
            ux = x0 + m + 4 + k * cell
            c.line([(ux, y + 0.3, z0 + m + 4), (ux, y + 0.3, z1 - m - 4)], (190, 190, 196), 0.8)
            uz = z0 + m + 4 + k * cz
            c.line([(x0 + m + 4, y + 0.3, uz), (x1 - m - 4, y + 0.3, uz)], (190, 190, 196), 0.8)


def pencil(c, a, b, w):
    """A pencil from its end a to its point b (3D), w thick."""
    ax, ay, az = a
    bx, by, bz = b
    t = 0.78
    mx, my, mz = ax + (bx - ax) * t, ay + (by - ay) * t, az + (bz - az) * t
    gx, gy, gz = ax + (bx - ax) * 0.93, ay + (by - ay) * 0.93, az + (bz - az) * 0.93
    c.line([a, (mx, my, mz)], shade(YELLOW, 0.6)[:3], w * 1.25)
    c.line([a, (mx, my, mz)], YELLOW, w)
    c.line([(ax, ay, az + w * 0.2), (mx, my, mz + w * 0.2)], shade(YELLOW, 1.0)[:3], w * 0.3)
    c.line([(mx, my, mz), (gx, gy, gz)], WOOD, w * 0.7)
    c.line([(gx, gy, gz), b], DARK, w * 0.35)
    ex, ey, ez = ax + (bx - ax) * 0.08, ay + (by - ay) * 0.08, az + (bz - az) * 0.08
    c.line([a, (ex, ey, ez)], (230, 130, 150), w * 1.1)   # the eraser


def icon_editor(c):
    """The Icon Editor: the canvas of big pixels, a pencil drawing on it."""
    pixel_board(c)
    w = 20 if c.small else 15
    pencil(c, (84, 12, 132), (10, 6, 30), w)


SET_F = [("icon-editor", "Icon Editor", icon_editor)]   # (0.9 step 8: the owner chose A of three)


# ---------------------------------------------------------- set G: the Text Editor (0.9 step 9)

def caret(c, y, x, z0, z1, w):
    """A text cursor (an I-beam) on a page."""
    c.on_y(y, sq(x - w / 2, x + w / 2, z0, z1), BLUE, edge=False)
    c.on_y(y, sq(x - w * 2, x + w * 2, z1 - w, z1), BLUE, edge=False)
    c.on_y(y, sq(x - w * 2, x + w * 2, z0, z0 + w), BLUE, edge=False)


def text_editor(c):
    """The Text Editor: a page of text, the last line half typed, the text cursor after it."""
    def content(c, y):
        if c.small:
            lines(c, y, 46, 92, 15, 7, GREYTEXT)
            bar(c, y, PX0 + 9, PX0 + 38, 28, 7, GREYTEXT)
            caret(c, y + 0.1, PX0 + 50, 13, 41, 6)
        else:
            lines(c, y, 39, 96, 9, 3.5, GREYTEXT)
            bar(c, y, PX0 + 9, PX0 + 42, 21, 3.5, GREYTEXT)
            caret(c, y + 0.1, PX0 + 50, 10, 32, 3.5)
    page(c, content=content)


SET_G = [("text-editor", "Text Editor", text_editor)]   # (0.9 step 9: the owner chose B of three)


# ------------------------------------------------------------- set H: the Shredder (0.10 step 3)

def paper_in(c, x0, x1, z0, z1, y=0):
    """A sheet standing in a slot, text on its face (lower left)."""
    c.box(x0, x1, y - 1.5, y + 1.5, z0, z1, WHITE)
    if c.small:
        for z in (z1 - 14, z1 - 30):
            bar(c, y + 1.6, x0 + 8, x1 - 8, z, 7, GREYTEXT)
    else:
        lines(c, y + 1.6, z0 + 8, z1 - 10, 9, 3.5, GREYTEXT, x0=x0 + 8, x1=x1 - 8)


def shredder(c):
    """The Shredder: a page going through a roller, whole above it, cut into strips below."""
    x0, x1 = -40, 40
    paper_in(c, x0, x1, 64, 140)
    c.box(x0 - 12, x1 + 12, -8, 8, 52, 66, CABINET)
    c.on_y(8.1, sq(x0 - 12, x1 + 12, 57, 61), METAL, edge=False)
    w, gap = (12, 4) if c.small else (7, 3)
    x, i = x0, 0
    ends = (6, 0, 10, 2, 8, 4, 0, 7)
    while x + w <= x1 + 0.1:
        dz = ends[i % len(ends)]
        c.box(x, x + w, -1.5 + i % 2 * 3, 1.5 + i % 2 * 3, dz, 52, WHITE)
        x += w + gap
        i += 1


SET_H = [("shredder", "Shredder", shredder)]   # (0.10 step 3: the owner chose C of three)


# ------------------------------------------------ set I: the Remote Desktop object (0.10 step 7)

def desk_picture(c, x0, x1, z0, z1, y=-3.7):
    """The desktop on a screen: two icons at its upper left (as screens' own)."""
    h = z1 - z0
    for k in (0.78, 0.55):
        z = z0 + h * k
        c.on_y(y, sq(x0 + 8, x0 + 8 + h * 0.13, z, z + h * 0.11), YELLOW, edge=False)


def remote_b(c):
    """The Remote Desktop object: the same screen somewhere else: a monitor, and a smaller one in
    front showing the same desktop."""
    monitor(c, -90, 14, 34, 110, TEAL)
    desk_picture(c, -84, 8, 40, 104)
    x0, x1 = (34, 92) if c.small else (40, 92)               # the other: to its right, nearer
    c.box(x0 - 4, x1 + 4, 8, 22, 0, 4, PLASTIC_D)
    c.box(x0, x1, 10, 20, 4, 48, PLASTIC)
    c.on_y(20.1, sq(x0 + 4, x1 - 4, 8, 44), TEAL)
    desk_picture(c, x0 + 4, x1 - 4, 8, 44, y=20.2)


SET_I = [("remote-desktop", "Remote Desktop", remote_b)]   # (0.10 step 7: the owner chose B of three)


# ------------------------------------------------ set J: the Scheme Editor (0.11 step 2)

def blobs_on(c, z, blobs, r):
    for (x, y), col in sorted(blobs, key=lambda b: b[0][0] + b[0][1]):
        c.prism(ellipse(x, y, r, r, 16), z, 5 if r < 14 else 7, col)


def scheme_ed_a(c):
    """The Scheme Editor: a window, and a painter's palette lying in front of it."""
    win(c, -84, 36, -18, 10, 126)
    c.prism(ellipse(30, 26, 58, 40, 40), 0, 6, WOOD)
    c.on_z(6.1, ellipse(0, 44, 8, 6, 16), shade(WOOD, 0.45), edge=False)
    if c.small:
        blobs_on(c, 6, [((10, 0), RED), ((40, -2), YELLOW), ((66, 18), BLUE)], 14)
    else:
        blobs_on(c, 6, [((-2, 12), RED), ((14, -6), YELLOW), ((38, -10), GREEN), ((62, 2), BLUE), ((76, 26), PURPLE)], 9)


SET_J = [("scheme-editor", "Scheme Editor", scheme_ed_a)]   # (0.11 step 2: the owner chose A of three)


SETS = {"A": SET_A, "B": SET_B, "C": SET_C, "D": SET_D, "E": SET_E, "F": SET_F, "G": SET_G, "H": SET_H, "I": SET_I, "J": SET_J}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--set", default="A", choices=sorted(SETS))
    ap.add_argument("--sizes", default="256,128,96,64,32")   # the standard sizes (docs/roadmap.md 0.4)
    a = ap.parse_args()
    sizes = [int(s) for s in a.sizes.split(",")]
    icons, out = SETS[a.set], f"{a.out}/set-{a.set}"
    imgs = {}
    for variant in ("outline", "flat"):
        os.makedirs(f"{out}/{variant}", exist_ok=True)
        for name, _, fn in icons:
            for s in sizes:
                im = render(fn, s, variant)
                im.save(f"{out}/{variant}/{name}-{s}.png")
                imgs[variant, name, s] = im
    sheets(out, imgs, sizes, icons, a.set)


if __name__ == "__main__":
    main()
