#!/usr/bin/env python3
"""Pixel art for the Claude companion app (Claw'd and his props).

Single source of truth: every sprite is drawn here as character art, then
  python tools/claude_sprites.py            -> main/apps/claude_sprites.c/.h
  python tools/claude_sprites.py --preview out.png   (contact sheet, 4x)

Sprites are stored as rectangles (runs merged vertically), so the firmware
draws each one with a handful of LVGL fills, at any integer scale, flipped
or rotated by 90 degrees.
"""
import math
import os
import struct
import sys
import zlib

# ------------------------------------------------------------------ palette
PALETTE = [
    (".", None),        # transparent (index 0, never emitted)
    ("C", 0xD97757),    # Claw'd body (Claude orange)
    ("L", 0xEFA184),    # highlight
    ("S", 0xA9503A),    # shade / legs
    ("K", 0x1A0F0C),    # eyes
    ("W", 0xFFFFFF),    # white
    ("w", 0xD5D5DE),    # light grey
    ("g", 0x9B9BA8),    # grey
    ("G", 0x62626F),    # dark grey
    ("H", 0x34343F),    # top hat
    ("R", 0xE5383B),    # red
    ("r", 0x8E1518),    # dark red
    ("Y", 0xFFD23F),    # yellow
    ("y", 0xD9A21B),    # gold
    ("B", 0x5EC8FF),    # blue (sweat, notes)
    ("b", 0x2E86C8),    # dark blue
    ("c", 0xBFEFFF),    # lens glass
    ("T", 0xC4935A),    # deerstalker tan
    ("t", 0x7E5532),    # deerstalker brown
    ("N", 0x5B3A1F),    # wood handle
    ("P", 0xC77DFF),    # purple
    ("E", 0x4ADE80),    # green
    ("k", 0x2A2A33),    # keyboard body
    ("m", 0xA9A9B6),    # key
    ("M", 0xF4F4FA),    # key lit
]
PAL_IDX = {ch: i for i, (ch, _) in enumerate(PALETTE)}


class Grid:
    def __init__(self, w, h, rows=None):
        self.w, self.h = w, h
        self.px = [["."] * w for _ in range(h)]
        if rows:
            for y, row in enumerate(rows):
                assert len(row) == w, f"row {y} is {len(row)} wide, expected {w}: {row!r}"
                for x, ch in enumerate(row):
                    self.px[y][x] = ch

    @staticmethod
    def art(rows):
        return Grid(len(rows[0]), len(rows), rows)

    def set(self, x, y, ch):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.px[y][x] = ch

    def get(self, x, y):
        return self.px[y][x] if 0 <= x < self.w and 0 <= y < self.h else "."

    def copy(self):
        g = Grid(self.w, self.h)
        g.px = [r[:] for r in self.px]
        return g

    def paste(self, other, ox, oy):
        for y in range(other.h):
            for x in range(other.w):
                if other.px[y][x] != ".":
                    self.set(ox + x, oy + y, other.px[y][x])
        return self

    def recolor(self, src, dst):
        for row in self.px:
            for i, ch in enumerate(row):
                if ch == src:
                    row[i] = dst
        return self

    def outline(self, ch="K"):
        """Grow a 1-cell border (8-neighbourhood) around everything opaque."""
        g = Grid(self.w + 2, self.h + 2)
        g.paste(self, 1, 1)
        out = g.copy()
        for y in range(g.h):
            for x in range(g.w):
                if g.px[y][x] != ".":
                    continue
                if any(g.get(x + dx, y + dy) != "." for dx in (-1, 0, 1) for dy in (-1, 0, 1)):
                    out.px[y][x] = ch
        return out

    def rects(self):
        """Merge identical horizontal runs of consecutive rows into rectangles."""
        runs = []
        for y in range(self.h):
            x = 0
            row = []
            while x < self.w:
                ch = self.px[y][x]
                if ch == ".":
                    x += 1
                    continue
                x0 = x
                while x < self.w and self.px[y][x] == ch:
                    x += 1
                row.append((x0, x - x0, ch))
            runs.append(row)
        used = [set() for _ in range(self.h)]
        out = []
        for y in range(self.h):
            for r in runs[y]:
                if r in used[y]:
                    continue
                h = 1
                while y + h < self.h and r in runs[y + h] and r not in used[y + h]:
                    used[y + h].add(r)
                    h += 1
                out.append((r[0], y, r[1], h, PAL_IDX[r[2]]))
        return out


# ------------------------------------------------------------------ Claw'd
# 16 x 10 cells, proportions of the Claude Code mascot: body 12 x 8 (x2..13 / y0..7),
# arms 2 cells on each side at y4..5, eyes 1 x 2 at x4 / x11, four legs y8..9.
CW, CH = 16, 10
EYE_X = (4, 11)


def mirror_x(pts):
    return [(CW - 1 - x, y) for x, y in pts]


ARMS = {  # right arm, in cells (the left one is mirrored)
    "mid":   [(14, 4), (15, 4), (14, 5), (15, 5)],
    "up":    [(14, 4), (14, 3), (15, 3), (15, 2), (15, 1)],
    "high":  [(14, 4), (14, 3), (14, 2), (15, 2), (15, 1), (15, 0)],
    "head":  [(14, 4), (15, 3), (15, 2), (14, 1)],
    "tdown": [(14, 5), (15, 5), (14, 6), (15, 6)],
    "tup":   [(14, 3), (15, 3), (14, 4), (15, 4)],
    "out":   [(14, 4), (15, 4), (14, 5), (15, 5), (15, 3)],
    "none":  [],
}

LEGS = {
    "stand": {3: 2, 5: 2, 10: 2, 12: 2},
    "walkA": {3: 2, 5: 1, 10: 2, 12: 1},
    "walkB": {3: 1, 5: 2, 10: 1, 12: 2},
    "tuck":  {3: 1, 5: 1, 10: 1, 12: 1},
    "none":  {},
}


def eyes_pts(kind, dx=0, dy=0):
    pts = []
    for i, ex in enumerate(EYE_X):
        s = -1 if i == 0 else 1          # outward direction
        if kind == "open":
            p = [(ex, 2), (ex, 3)]
        elif kind == "closed":
            p = [(ex, 3), (ex - s, 3)]
        elif kind == "happy":
            p = [(ex - 1, 3), (ex, 2), (ex + 1, 3)]
        elif kind == "squint":           # > <
            p = [(ex - s, 2), (ex, 3), (ex - s, 4)]
        elif kind == "x":
            p = [(ex - 1, 1), (ex + 1, 1), (ex, 2), (ex - 1, 3), (ex + 1, 3)]
        elif kind == "big":
            p = [(ex, 1), (ex, 2), (ex, 3)]
        else:
            raise ValueError(kind)
        pts += [(x + dx, y + dy) for x, y in p]
    return pts


def clawd(eyes="open", look=(0, 0), right="mid", left="mid", legs="stand", sweat=False):
    g = Grid(CW, CH)
    for y in range(0, 8):
        for x in range(2, 14):
            g.set(x, y, "C")
    for x in range(2, 14):
        g.set(x, 7, "S")
    # a few highlight pixels on the top-left corner
    for p in [(3, 0), (4, 0), (5, 0), (3, 1)]:
        g.set(*p, "L")
    for p in ARMS[right]:
        g.set(*p, "C")
    for p in mirror_x(ARMS[left]):
        g.set(*p, "C")
    for x, h in LEGS[legs].items():
        for y in range(8, 8 + h):
            g.set(x, y, "S")
    for p in eyes_pts(eyes, *look):
        g.set(*p, "K")
    if sweat:
        g.set(13, 0, "B")
    return g


# ------------------------------------------------------------------ props
TOP_HAT = Grid.art([
    "..HHHHHH..",
    "..GHHHHH..",
    "..GHHHHH..",
    "..GHHHHH..",
    "..RRRRRR..",
    "..GHHHHH..",
    "GGGGGGGGGG",
    "HHHHHHHHHH",
])


def deerstalker():
    # dome in houndstooth checks, peaks front and back, ear flaps tied on top
    mask = [
        "......NNNN......",
        ".....XXXXXX.....",
        "...XXXXXXXXXX...",
        "..XXXXXXXXXXXX..",
        "..XXXXXXXXXXXX..",
        "..XXXXXXXXXXXX..",
        "ttXXXXXXXXXXXXtt",
        "t..............t",
    ]
    g = Grid(16, len(mask))
    for y, row in enumerate(mask):
        for x, ch in enumerate(row):
            if ch == "X":
                g.set(x, y, "T" if (x + y) % 2 == 0 else "t")
            elif ch != ".":
                g.set(x, y, ch)
    return g


def magnifier():
    g = Grid(12, 12)
    cx = cy = 4.0
    for y in range(9):
        for x in range(9):
            d = math.hypot(x - cx, y - cy)
            if d <= 3.0:
                g.set(x, y, "c")
            elif d <= 4.3:
                g.set(x, y, "y")
    # the magnified eye and a glint
    for p in [(4, 2), (5, 2), (4, 3), (5, 3), (4, 4), (5, 4), (4, 5), (5, 5)]:
        g.set(*p, "K")
    g.set(2, 2, "W")
    g.set(2, 3, "W")
    for i in range(4):
        g.set(8 + i, 8 + i, "N")
        g.set(7 + i, 8 + i, "N")
    return g


def keyboard(lit=()):
    rows = [
        "gggggggggggggggggggg",
        "kmmkmmkmmkmmkmmkmmkk",
        "kkmmkmmkmmkmmkmmkmmk",
        "kmmkmmkmmkmmkmmkmmkk",
        "kkkkmmmmmmmmmmmmkkkk",
        "GGGGGGGGGGGGGGGGGGGG",
    ]
    g = Grid.art(rows)
    for (x, y) in lit:
        # light the whole key (2 cells) under (x, y)
        if g.get(x, y) == "m":
            g.set(x, y, "M")
            if g.get(x + 1, y) == "m":
                g.set(x + 1, y, "M")
            elif g.get(x - 1, y) == "m":
                g.set(x - 1, y, "M")
    return g


def smoke(blobs, w=26, h=18, holes=()):
    """Cloud from (cx, cy, r) blobs: white core, light grey rim, grey edge."""
    g = Grid(w, h)
    for y in range(h):
        for x in range(w):
            best = 99
            for cx, cy, r in blobs:
                best = min(best, math.hypot(x - cx, (y - cy) * 1.15) - r)
            if best > 0.6:
                continue
            ch = "W" if best <= -1.6 else "w" if best <= -0.4 else "g"
            # light comes from the top-left: shade the bottom of each puff
            if ch == "W" and any(math.hypot(x - cx, y - cy) < r and y - cy > r * 0.45 for cx, cy, r in blobs):
                ch = "w"
            g.set(x, y, ch)
    for hx, hy, hr in holes:
        for y in range(h):
            for x in range(w):
                if math.hypot(x - hx, y - hy) <= hr:
                    g.set(x, y, ".")
    return g


SMOKE_FRAMES = [
    smoke([(13, 9, 3.2), (10, 10, 2.2), (16, 10, 2.2)]),
    smoke([(13, 8, 5.0), (8, 10, 3.6), (18, 10, 3.6), (11, 5, 3.0), (16, 5, 3.0)]),
    smoke([(13, 8, 6.5), (6, 10, 4.6), (20, 10, 4.6), (9, 4, 4.2), (17, 4, 4.2), (13, 13, 4.5)]),
    smoke([(13, 8, 6.2), (5, 10, 4.4), (21, 10, 4.4), (9, 4, 4.0), (17, 4, 4.0), (13, 14, 3.8)],
          holes=[(13, 8, 3.0), (7, 11, 1.6), (19, 6, 1.8)]),
    smoke([(4, 10, 2.2), (22, 9, 2.0), (9, 3, 1.9), (18, 3, 1.8), (13, 15, 1.6)]),
]


def letters(text, color, glyphs):
    cells = [Grid.art(glyphs[c]) for c in text]
    w = sum(c.w for c in cells) + len(cells) - 1
    h = max(c.h for c in cells)
    g = Grid(w, h)
    x = 0
    for c in cells:
        g.paste(c, x, h - c.h)
        x += c.w + 1
    g.recolor("#", color)
    return g


FONT = {
    "P": ["####.", "#...#", "#...#", "####.", "#....", "#....", "#...."],
    "O": [".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."],
    "F": ["#####", "#....", "#....", "####.", "#....", "#....", "#...."],
    "!": ["##", "##", "##", "##", "##", "..", "##"],
    "Z": ["#####", "...#.", "..#..", ".#...", "#####"],
    "?": [".###.", "#...#", "....#", "..##.", "..#..", ".....", "..#.."],
}


def glyph(rows, color):
    return Grid.art(rows).recolor("#", color)



def line_grid(w, h, x0, y0, x1, y1, lo, hi, split=0.45):
    """A 1-cell line from (x0, y0) to (x1, y1): colour lo near the start, hi after `split`."""
    g = Grid(w, h)
    n = max(abs(x1 - x0), abs(y1 - y0))
    for i in range(n + 1):
        k = i / n if n else 0
        g.set(round(x0 + (x1 - x0) * k), round(y0 + (y1 - y0) * k), lo if k < split else hi)
    return g


def fishing_rod(forward):
    """Held at the bottom-left; forward = cast towards the right, else raised back."""
    if forward:
        g = line_grid(14, 12, 0, 11, 13, 0, "N", "g")
        reel = (2, 8)
        g.set(13, 0, "W")
    else:
        g = line_grid(8, 14, 6, 13, 1, 0, "N", "g")
        reel = (4, 9)
        g.set(1, 0, "W")
    for dx, dy, ch in ((0, 0, "G"), (1, 0, "G"), (0, 1, "G"), (1, 1, "w")):
        g.set(reel[0] + dx, reel[1] + dy, ch)
    return g


# ------------------------------------------------------------------ catalogue
def build():
    S = {}
    # base poses
    S["CL_STAND"] = clawd()
    S["CL_BLINK"] = clawd(eyes="closed")
    S["CL_LOOK"] = clawd(look=(1, 0))
    S["CL_WALK_A"] = clawd(look=(1, 0), legs="walkA")
    S["CL_WALK_B"] = clawd(look=(1, 0), legs="walkB")
    S["CL_THINK_A"] = clawd(look=(1, -1), right="head")
    S["CL_THINK_B"] = clawd(look=(0, -1), right="head", left="mid")
    S["CL_THINK_C"] = clawd(eyes="closed", right="head")
    S["CL_JUMP"] = clawd(eyes="happy", right="high", left="high", legs="tuck")
    S["CL_HAPPY"] = clawd(eyes="happy", right="up", left="up")
    S["CL_WAVE_A"] = clawd(eyes="big", right="high")
    S["CL_WAVE_B"] = clawd(eyes="big", right="up")
    S["CL_KO_A"] = clawd(eyes="x", right="out", left="out", legs="walkA")
    S["CL_KO_B"] = clawd(eyes="x", right="out", left="out", legs="walkB")
    S["CL_HIT"] = clawd(eyes="squint", right="high", left="high", legs="tuck")
    S["CL_SLEEP"] = clawd(eyes="closed", legs="none")
    S["CL_LISTEN"] = clawd(look=(0, -1), right="head", left="head")
    # magic trick
    S["CL_REACH"] = clawd(look=(-1, 0), right="none")
    S["CL_HOLD"] = clawd(eyes="happy", right="high")
    # typing behind the keyboard
    S["CL_TYPE_A"] = clawd(eyes="squint", right="tdown", left="tup")
    S["CL_TYPE_B"] = clawd(eyes="squint", right="tup", left="tdown", sweat=True)
    # sherlock walk (looking through the lens on the right eye)
    S["CL_SEEK_A"] = clawd(look=(1, 0), right="up", legs="walkA")
    S["CL_SEEK_B"] = clawd(look=(1, 0), right="up", legs="walkB")
    S["CL_SEEK_DOWN"] = clawd(look=(1, 1), right="up")
    # thinking while pacing, hand on the head
    S["CL_PACE_A"] = clawd(look=(0, -1), right="head", legs="walkA")
    S["CL_PACE_B"] = clawd(look=(0, -1), right="head", legs="walkB")
    # model swap: the fisher and the one who gets hooked
    S["CL_CAST"] = clawd(eyes="squint", right="high")
    S["CL_SHOCK"] = clawd(eyes="big", right="high", left="high", legs="tuck")

    S["TOP_HAT"] = TOP_HAT
    S["DEERSTALKER"] = deerstalker()
    S["LENS"] = magnifier()
    S["KEYB_A"] = keyboard(lit=[(1, 1), (9, 2), (15, 3), (8, 4)])
    S["KEYB_B"] = keyboard(lit=[(4, 1), (13, 1), (7, 3), (17, 2)])
    for i, f in enumerate(SMOKE_FRAMES):
        S[f"SMOKE_{i}"] = f
    S["POOF"] = letters("POOF!", "W", FONT).outline("r")
    S["BANG"] = glyph(FONT["!"], "Y").outline("y")
    S["QUESTION"] = glyph(FONT["?"], "Y")
    S["ZED"] = glyph(FONT["Z"], "w")
    S["STAR"] = Grid.art(["..Y..", ".YYY.", "YYYYY", ".YYY.", ".Y.Y."])
    S["SPARKLE"] = Grid.art(["..Y..", "..Y..", "YYWYY", "..Y..", "..Y.."])
    S["SPARK_S"] = Grid.art([".W.", "WYW", ".W."])
    S["DROP"] = Grid.art([".B.", "BcB", "BBB", ".B."])
    S["NOTE"] = Grid.art(["..BBB", "..B.B", "..B..", "..B..", "BBB..", "BBB.."])
    S["ROD_FWD"] = fishing_rod(True)     # tip at cell (13, 0)
    S["ROD_UP"] = fishing_rod(False)     # tip at cell (1, 0)
    S["HOOK"] = Grid.art(["..g", "..g", "g.g", "g.g", ".g."])
    S["BULB"] = Grid.art([
        "..YYY..",
        ".YWYYY.",
        "YWYYYYY",
        "YYYYYYY",
        "YYYYYYY",
        ".YYYYY.",
        "..YyY..",
        "..www..",
        "..ggg..",
        "...g...",
    ])
    S["BOLT"] = Grid.art([
        "..YYYY",
        "..YYY.",
        ".YYY..",
        ".YYYYY",
        "YYYYY.",
        "...YY.",
        "..YY..",
        "..Y...",
        ".Y....",
    ])
    S["STREAK"] = Grid.art(["wwWWW"])
    S["PRINT"] = Grid.art(["k.k", "k.k"])
    S["DUST"] = Grid.art([".ww.", "wwww", ".ww."])
    S["FLAME_A"] = Grid.art(["..R..", ".RR..", ".RYR.", "RYYR.", "RYWYR", "RYWYR", ".RRR."])
    S["FLAME_B"] = Grid.art(["...R.", "..RR.", ".RYR.", ".RYYR", "RYWYR", "RYWYR", ".RRR."])
    for name, ch in (("R", "R"), ("Y", "Y"), ("B", "B"), ("E", "E"), ("P", "P")):
        S["CONF_" + name] = Grid.art([ch * 2, ch * 2])
    S["DOT_S"] = Grid.art(["WW", "WW"])
    S["DOT_M"] = Grid.art([".WW.", "WWWW", "WWWW", ".WW."])
    S["G_LBRACE"] = glyph([".##", ".#.", "##.", ".#.", ".##"], "E")
    S["G_RBRACE"] = glyph(["##.", ".#.", ".##", ".#.", "##."], "P")
    S["G_LT"] = glyph(["..#", ".#.", "#..", ".#.", "..#"], "B")
    S["G_GT"] = glyph(["#..", ".#.", "..#", ".#.", "#.."], "Y")
    S["G_SLASH"] = glyph(["..#", "..#", ".#.", "#..", "#.."], "E")
    S["G_SEMI"] = glyph([".#", "..", ".#", ".#", "#."], "P")
    # button icons (white, recoloured by the firmware if needed)
    S["IC_TERM"] = Grid.art([
        "W........",
        ".W.......",
        "..W......",
        ".W.......",
        "W...WWWWW",
    ])
    S["IC_MIC"] = Grid.art([
        "..WWW..",
        ".WWWWW.",
        ".WWWWW.",
        ".WWWWW.",
        "W.WWW.W",
        "W.....W",
        ".WWWWW.",
        "...W...",
        ".WWWWW.",
    ])
    S["IC_HAND"] = Grid.art([
        "...W.W...",
        ".W.W.W.W.",
        ".W.W.W.W.",
        ".WWWWWWW.",
        ".WWWWWWWW",
        ".WWWWWWW.",
        "..WWWWW..",
        "..WWWWW..",
    ])
    return S


# ------------------------------------------------------------------ output
def emit_c(sprites, cpath, hpath):
    names = list(sprites)
    h = [
        "/* Generated by tools/claude_sprites.py: do not edit */",
        "#pragma once",
        "#include <stdint.h>",
        "",
        "typedef struct { uint8_t x, y, w, h, c; } px_rect_t;",
        "typedef struct { uint8_t w, h; uint16_t n; const px_rect_t *r; } px_sprite_t;",
        "",
        f"#define PX_PALETTE_SIZE {len(PALETTE)}",
        "extern const uint32_t px_palette[PX_PALETTE_SIZE];",
        "",
    ]
    for ch, col in PALETTE[1:]:
        h.append(f"#define PXC_{'UP' if ch.isupper() else 'LO'}_{ch} {PAL_IDX[ch]}")
    h.append("")
    for n in names:
        h.append(f"extern const px_sprite_t SPR_{n};")
    c = [
        "/* Generated by tools/claude_sprites.py: do not edit */",
        '#include "claude_sprites.h"',
        "",
        "const uint32_t px_palette[PX_PALETTE_SIZE] = {",
        "    " + ", ".join(f"0x{(col or 0):06X}" for _, col in PALETTE) + ",",
        "};",
        "",
    ]
    total = 0
    for n in names:
        g = sprites[n]
        rs = g.rects()
        total += len(rs)
        c.append(f"static const px_rect_t R_{n}[] = {{")
        line = "   "
        for r in rs:
            item = " {%d,%d,%d,%d,%d}," % r
            if len(line) + len(item) > 100:
                c.append(line)
                line = "   "
            line += item
        c.append(line)
        c.append("};")
        c.append(f"const px_sprite_t SPR_{n} = {{{g.w}, {g.h}, {len(rs)}, R_{n}}};")
        c.append("")
    open(cpath, "w", newline="\n").write("\n".join(c))
    open(hpath, "w", newline="\n").write("\n".join(h) + "\n")
    print(f"{len(names)} sprites, {total} rects -> {cpath}")


def write_png(path, w, h, rgb):
    raw = b"".join(b"\x00" + bytes(rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h))

    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b"")
    open(path, "wb").write(png)


def preview(sprites, path, scale=4, cols=8, names=None):
    names = names or list(sprites)
    cell_w = max(sprites[n].w for n in names) * scale + 12
    cell_h = max(sprites[n].h for n in names) * scale + 12
    rows = (len(names) + cols - 1) // cols
    W, H = cols * cell_w, rows * cell_h
    img = bytearray(W * H * 3)
    for i in range(W * H):  # dark grey grid background
        img[i * 3:i * 3 + 3] = b"\x0c\x0c\x10"
    for i, n in enumerate(names):
        g = sprites[n]
        ox = (i % cols) * cell_w + 6
        oy = (i // cols) * cell_h + 6
        for y in range(g.h * scale):
            for x in range(g.w * scale):
                o = ((oy + y) * W + ox + x) * 3
                img[o:o + 3] = b"\x00\x00\x00"
        for x0, y0, w, h, ci in g.rects():
            col = PALETTE[ci][1]
            px = bytes([(col >> 16) & 255, (col >> 8) & 255, col & 255])
            for y in range((y0) * scale, (y0 + h) * scale):
                for x in range(x0 * scale, (x0 + w) * scale):
                    o = ((oy + y) * W + ox + x) * 3
                    img[o:o + 3] = px
    write_png(path, W, H, img)
    for i, n in enumerate(names):
        print(f"{i:2d} {n}", end="   " if (i + 1) % cols else "\n")
    print(f"\npreview -> {path} ({W}x{H})")


def main():
    sprites = build()
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    if len(sys.argv) >= 3 and sys.argv[1] == "--preview":
        names = sys.argv[4].split(",") if len(sys.argv) > 4 else None
        preview(sprites, sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 4, names=names)
        return
    emit_c(sprites, os.path.join(root, "main", "apps", "claude_sprites.c"),
           os.path.join(root, "main", "apps", "claude_sprites.h"))


if __name__ == "__main__":
    main()
