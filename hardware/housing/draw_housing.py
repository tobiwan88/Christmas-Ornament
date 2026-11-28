#!/usr/bin/env python3
"""Technical drawings of the TREE-01 housing, cut from the exported STL files (numpy + PIL only).

Every outline is a slice of the STL, so the drawing shows the mesh that will be printed, not the generator's intent.
Dimension values are nominal numbers from gen_housing.P, except where a label says (mesh): those are measured on the STL (measure_mesh).

Usage: python3 draw_housing.py [OUTDIR]      (default drawings/; reads cad/tree01_tray.stl and cad/tree01_lid.stl, or $HOUSING_CAD)
Frame (mm): z = 0 outside of the front wall, +z toward the lid; the top views look down -z (back view, tree tip up).
"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gen_housing as G  # noqa: E402

P = G.P
INK, TRAY, LID, DIM, GRID = (20, 20, 20), (30, 90, 160), (200, 90, 20), (150, 0, 0), (225, 225, 225)


def load_stl(path):
    raw = open(path, "rb").read()
    n = int(np.frombuffer(raw, dtype="<u4", count=1, offset=80)[0])
    rec = np.frombuffer(raw, dtype=np.dtype([("n", "<f4", 3), ("v", "<f4", (3, 3)), ("a", "<u2")]), count=n, offset=84)
    return rec["v"].astype(float)          # (n, 3 vertices, 3 coords)


def slice_mesh(tri, axis, c):
    """Segments (p, q) in the two remaining coordinates where plane coord[axis] = c cuts the triangles."""
    a, b = [i for i in range(3) if i != axis]
    d = tri[:, :, axis] - c
    segs = []
    for i, j in ((0, 1), (1, 2), (2, 0)):
        m = (d[:, i] * d[:, j]) < 0
        t = d[m, i] / (d[m, i] - d[m, j])
        pts = tri[m, i, :] + (tri[m, j, :] - tri[m, i, :]) * t[:, None]
        segs.append((np.where(m)[0], pts[:, [a, b]]))
    out = []
    # pair the two intersection points of each triangle
    idx = {}
    for tidx, pts in segs:
        for k, t in enumerate(tidx):
            idx.setdefault(int(t), []).append(pts[k])
    for t, p in idx.items():
        if len(p) == 2:
            out.append((p[0], p[1]))
    return out


class Sheet:
    def __init__(self, w, h, title):
        self.im = Image.new("RGB", (w, h), (255, 255, 255))
        self.d = ImageDraw.Draw(self.im)
        self.w, self.h = w, h
        try:
            self.f = ImageFont.truetype("/System/Library/Fonts/Supplemental/Arial.ttf", 22)
            self.fs = ImageFont.truetype("/System/Library/Fonts/Supplemental/Arial.ttf", 17)
            self.fb = ImageFont.truetype("/System/Library/Fonts/Supplemental/Arial Bold.ttf", 30)
        except OSError:
            self.f = self.fs = self.fb = ImageFont.load_default()
        self.d.rectangle([10, 10, w - 10, h - 10], outline=INK, width=3)
        self.d.rectangle([10, h - 90, w - 10, h - 10], outline=INK, width=2)
        self.d.text((30, h - 80), title, font=self.fb, fill=INK)
        self.d.text((30, h - 42), "TREE-01 housing v4 | mm | first angle not implied | outlines are mesh slices of the STL | nominal labels from gen_housing.P",
                    font=self.fs, fill=INK)

    def save(self, path):
        self.im.save(path)


class View:
    """Maps model coordinates (u, v) (v up) to pixels inside a rectangle, with a scale in px per mm."""

    def __init__(self, sheet, ox, oy, scale, u0, v0, clip=None):
        self.s, self.sc, self.ox, self.oy, self.k, self.u0, self.v0 = sheet, sheet, ox, oy, scale, u0, v0
        self.clip = clip          # (x0, y0, x1, y1) in pixels

    def _clip(self, a, b):
        if not self.clip:
            return a, b
        x0, y0, x1, y1 = self.clip
        dx, dy = b[0] - a[0], b[1] - a[1]
        t0, t1 = 0.0, 1.0
        for p, q in ((-dx, a[0] - x0), (dx, x1 - a[0]), (-dy, a[1] - y0), (dy, y1 - a[1])):
            if p == 0:
                if q < 0:
                    return None
            else:
                r = q / p
                if p < 0:
                    if r > t1:
                        return None
                    t0 = max(t0, r)
                else:
                    if r < t0:
                        return None
                    t1 = min(t1, r)
        return (a[0] + t0 * dx, a[1] + t0 * dy), (a[0] + t1 * dx, a[1] + t1 * dy)

    def px(self, u, v):
        return (self.ox + (u - self.u0) * self.k, self.oy - (v - self.v0) * self.k)

    def segs(self, segs, col, w=2):
        for p, q in segs:
            c = self._clip(self.px(*p), self.px(*q))
            if c:
                self.s.d.line(list(c), fill=col, width=w)

    def line(self, p, q, col=INK, w=1):
        self.s.d.line([self.px(*p), self.px(*q)], fill=col, width=w)

    def text(self, p, t, col=INK, anchor="la", small=False):
        self.s.d.text(self.px(*p), t, font=self.s.fs if small else self.s.f, fill=col, anchor=anchor)

    def arrow(self, a, b, col=DIM):
        pa, pb = self.px(*a), self.px(*b)
        self.s.d.line([pa, pb], fill=col, width=1)
        ang = math.atan2(pb[1] - pa[1], pb[0] - pa[0])
        for tip, sg in ((pa, 1), (pb, -1)):
            for da in (0.35, -0.35):
                e = (tip[0] + sg * 12 * math.cos(ang + da), tip[1] + sg * 12 * math.sin(ang + da))
                self.s.d.line([tip, e], fill=col, width=1)

    def dim(self, p, q, off, text, horizontal=True, small=False):
        """Dimension between model points p and q, drawn `off` mm away (perpendicular), with extension lines."""
        if horizontal:
            y = max(p[1], q[1]) + off if off > 0 else min(p[1], q[1]) + off
            a, b = (p[0], y), (q[0], y)
            self.line(p, (p[0], y + (0.5 if off > 0 else -0.5)), DIM)
            self.line(q, (q[0], y + (0.5 if off > 0 else -0.5)), DIM)
            self.arrow(a, b)
            self.text(((p[0] + q[0]) / 2, y), text, DIM, "mb", small)
        else:
            x = max(p[0], q[0]) + off if off > 0 else min(p[0], q[0]) + off
            a, b = (x, p[1]), (x, q[1])
            self.line(p, (x + (0.5 if off > 0 else -0.5), p[1]), DIM)
            self.line(q, (x + (0.5 if off > 0 else -0.5), q[1]), DIM)
            self.arrow(a, b)
            self.text((x, (p[1] + q[1]) / 2), text, DIM, "rm" if off < 0 else "lm", small)

    def grid(self, u1, v1, step=10):
        for u in np.arange(math.ceil(self.u0 / step) * step, u1, step):
            self.s.d.line([self.px(u, self.v0), self.px(u, v1)], fill=GRID, width=1)
        for v in np.arange(math.ceil(self.v0 / step) * step, v1, step):
            self.s.d.line([self.px(self.u0, v), self.px(u1, v)], fill=GRID, width=1)


def _intervals(segs, c):
    """Material intervals along the first plane axis at second-axis value c of a 2-D section (even-odd crossings)."""
    xs = []
    for p, q in segs:
        if (p[1] - c) * (q[1] - c) < 0:
            t = (c - p[1]) / (q[1] - p[1])
            xs.append(p[0] + t * (q[0] - p[0]))
    xs.sort()
    return [(xs[i], xs[i + 1]) for i in range(0, len(xs) - 1, 2)]


def _boundary(segs, zs, pick):
    return [pick([v for iv in _intervals(segs, z) if 17.5 < iv[0] < 22.5 for v in iv[:1]] or [None]) for z in zs]


def measure_mesh(tray, lid):
    """Values the drawings label, measured on the STL (the DFM review found three labels that disagreed with the mesh)."""
    m = {}
    # snap ramps: tray section y = 8.013, S2 side: material starts at x = a(z) (rabbet face 22 - d_rab)
    st = slice_mesh(tray, 1, 8.013)
    zr = P["z_rab"]
    zs = np.arange(zr + 1.0, zr + 4.2, 0.005)
    a = np.array([min([iv[0] for iv in _intervals(st, z) if 19.0 < iv[0] < 21.0] or [np.nan]) for z in zs])
    face = 22 - P["d_rab"]
    tip = np.nanmin(a)
    m["bump_tip_x"] = tip
    m["bump_proud"] = face - tip
    # lower ramp: between 20 % and 80 % of the radial range above the 0.10 land
    def slope(lo_r, hi_r, rising):
        sel = [(z, x) for z, x in zip(zs, a) if tip + lo_r <= x <= tip + hi_r and (z < zr + 2.5) == rising]
        z1, x1 = sel[0] if rising else sel[-1]
        z2, x2 = sel[-1] if rising else sel[0]
        return math.degrees(math.atan2(abs(x2 - x1), abs(z2 - z1))), (z1, z2)
    m["ramp_bot_deg"], m["ramp_bot_z"] = slope(0.10, 0.35, True)
    m["ramp_top_deg"], m["ramp_top_z"] = slope(0.10, 0.35, False)
    # lid hook: skirt inner, recess back, shoulder
    sl = slice_mesh(lid, 1, 8.013)
    zz = np.arange(zr + 0.05, zr + 5.0, 0.01)
    inner = []
    for z in zz:
        iv = [i for i in _intervals(sl, z) if 17.5 < i[0] < 20.0]
        inner.append(iv[0][1] if iv else np.nan)
    inner = np.array(inner)
    m["skirt_inner_x"] = np.nanmax(inner)
    m["recess_back_x"] = np.nanmin(inner)
    rec = zz[inner < m["skirt_inner_x"] - 0.1]
    m["shoulder_z"], m["recess_top_z"] = rec.min(), rec.max()
    m["engagement"] = m["skirt_inner_x"] - tip
    # tab thickness at mid height
    iv = [i for i in _intervals(sl, 14.0) if 17.5 < i[0] < 20.5]
    m["tab_t"] = iv[0][1] - iv[0][0]
    # finger F2: opening width at the pocket floor level, web width, root to cone
    xf, yf = G.xc(G.FINGERS_B[1][0]), G.yc(G.FINGERS_B[1][1])
    sg = slice_mesh(lid, 2, P["zl"] - 0.8)               # inside the pocket (above the web top at zt + 1.0)
    row = _intervals([((p[0], p[1]), (q[0], q[1])) for p, q in sg], yf + 8.0)
    gap = [(row[i][1], row[i + 1][0]) for i in range(len(row) - 1)]
    g0 = [g for g in gap if g[0] < xf < g[1]]
    m["finger_opening_w"] = (g0[0][1] - g0[0][0]) if g0 else float("nan")
    sg = slice_mesh(lid, 2, P["zt"] + 0.5 * G.FINGER_T)  # web level
    row = _intervals(sg, yf + 8.0)
    w0 = [r for r in row if r[0] < xf < r[1]]
    m["finger_web_w"] = (w0[0][1] - w0[0][0]) if w0 else float("nan")
    sx = slice_mesh(lid, 0, xf + 0.013)                   # (y, z) section along the finger
    op = _intervals(sx, P["zl"] - 0.8)
    gy = [(op[i][1], op[i + 1][0]) for i in range(len(op) - 1)]
    sel = [g for g in gy if g[0] < yf + 8.0 < g[1]]
    cone = _intervals(sx, P["zA_out"] - P["finger_crush"] + 0.3)
    cc = [c for c in cone if c[0] < yf + 13.0 < c[1]]
    if sel and cc:
        m["finger_root_y"] = sel[0][0]
        m["finger_cone_y"] = 0.5 * (cc[0][0] + cc[0][1])
        m["finger_root_to_cone"] = abs(m["finger_cone_y"] - sel[0][0]) if yf < 90 else abs(m["finger_cone_y"] - sel[0][0])
    return m


def _intervals(segs, c):
    """Material intervals along the first plane axis at second-axis value c of a 2-D section (even-odd crossings)."""
    xs = []
    for p, q in segs:
        if (p[1] - c) * (q[1] - c) < 0:
            t = (c - p[1]) / (q[1] - p[1])
            xs.append(p[0] + t * (q[0] - p[0]))
    xs.sort()
    return [(xs[i], xs[i + 1]) for i in range(0, len(xs) - 1, 2)]


def measure_mesh(tray, lid):
    """Values the drawings label, measured on the STL (the DFM review found three labels that disagreed with the mesh)."""
    m = {}
    zr = P["z_rab"]
    # snap ramps: tray section y = 8.013, S2 side: material starts at x = a(z) (rabbet face 22 - d_rab)
    st = slice_mesh(tray, 1, 8.013)
    zs = np.arange(zr + 1.0, zr + 4.2, 0.005)
    a = np.array([min([iv[0] for iv in _intervals(st, z) if 19.0 < iv[0] < 21.0] or [np.nan]) for z in zs])
    face = 22 - P["d_rab"]
    tip = np.nanmin(a)
    m["bump_tip_x"] = tip
    m["bump_proud"] = face - tip

    def slope(lo_r, hi_r, rising):
        sel = [(z, x) for z, x in zip(zs, a) if tip + lo_r <= x <= tip + hi_r and (z < zr + 2.4) == rising]
        z1, x1 = sel[0]
        z2, x2 = sel[-1]
        return math.degrees(math.atan2(abs(x2 - x1), abs(z2 - z1))), (z1, z2)
    # between 0.10 (above the land) and 0.35 of the radial height
    m["ramp_bot_deg"], m["ramp_bot_z"] = slope(0.10, 0.35, True)
    m["ramp_top_deg"], m["ramp_top_z"] = slope(0.10, 0.35, False)
    # lid hook: skirt inner, recess back, shoulder
    sl = slice_mesh(lid, 1, 8.013)
    zz = np.arange(zr + 0.05, zr + 5.0, 0.01)
    inner = []
    for z in zz:
        iv = [i for i in _intervals(sl, z) if 17.5 < i[0] < 20.0]
        inner.append(iv[0][1] if iv else np.nan)
    inner = np.array(inner)
    m["skirt_inner_x"] = float(np.nanmax(inner))
    m["recess_back_x"] = float(np.nanmin(inner))
    rec = zz[inner < m["skirt_inner_x"] - 0.1]
    m["shoulder_z"], m["recess_top_z"] = float(rec.min()), float(rec.max())
    m["engagement"] = m["skirt_inner_x"] - float(tip)
    iv = [i for i in _intervals(sl, 14.0) if 17.5 < i[0] < 20.5]
    m["tab_t"] = iv[0][1] - iv[0][0]
    # finger F2: opening width at the pocket level, web width, root to cone
    xf, yf = G.xc(G.FINGERS_B[1][0]), G.yc(G.FINGERS_B[1][1])
    yrow = yf + 8.0
    row = _intervals(slice_mesh(lid, 2, P["zl"] - 0.8), yrow)
    gap = [(row[i][1], row[i + 1][0]) for i in range(len(row) - 1)]
    g0 = [g for g in gap if g[0] < xf < g[1]]
    m["finger_opening_w"] = (g0[0][1] - g0[0][0]) if g0 else float("nan")
    row = _intervals(slice_mesh(lid, 2, P["zt"] + 0.5 * G.FINGER_T), yrow)
    w0 = [r for r in row if r[0] < xf < r[1]]
    m["finger_web_w"] = (w0[0][1] - w0[0][0]) if w0 else float("nan")
    sx = slice_mesh(lid, 0, xf + 0.013)                   # (y, z) section along the finger
    op = _intervals(sx, P["zl"] - 0.8)
    gy = [(op[i][1], op[i + 1][0]) for i in range(len(op) - 1)]
    sel = [g for g in gy if g[0] < yrow < g[1]]
    cone = _intervals(sx, P["zA_out"] - P["finger_crush"] + 0.3)
    ycone = G.yc(G.FINGERS_B[1][1] + G.FINGERS_B[1][2] * G.FINGER_L)
    cc = [c for c in cone if c[0] < ycone < c[1]]
    if sel and cc:
        m["finger_root_y"] = sel[0][0]
        m["finger_cone_y"] = 0.5 * (cc[0][0] + cc[0][1])
        m["finger_root_to_cone"] = abs(m["finger_cone_y"] - sel[0][0])
    return m


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "drawings")
    os.makedirs(out, exist_ok=True)
    cad = os.environ.get("HOUSING_CAD", os.path.join(HERE, "cad"))
    tray = load_stl(os.path.join(cad, "tree01_tray.stl"))
    lid = load_stl(os.path.join(cad, "tree01_lid.stl"))
    zt, zl, zr = P["zt"], P["zl"], P["z_rab"]
    M = measure_mesh(tray, lid)
    print("measured:", {k: (round(v, 3) if isinstance(v, float) else v) for k, v in M.items()})

    # ---------------------------------------------------------------- sheet 1: plan views
    W, H = 3300, 2300
    s = Sheet(W, H, "D1  Plan views (back view, tip up): tray open side, rabbet, lid skirt, lid plate")
    k = 14.0
    v1 = View(s, 140, 80 + 118 * k, k, -6, -6)
    v1.grid(76, 116)
    v1.segs(slice_mesh(tray, 2, 3.013), TRAY, 3)
    v1.segs(slice_mesh(tray, 2, zr + 6.013), TRAY, 2)
    v1.text((-5, 114.5), "TRAY  slices z=3.0 (cavity + lower band) and z=%.1f (rabbet step, tab bumps)" % (zr + 6), TRAY)
    v1.dim((-P["d_out"], 100), (70 + P["d_out"], 100), 6, "%.1f" % (70 + 2 * P["d_out"]), True)
    v1.dim((-P["d_out"], -P["d_out"]), (-P["d_out"], 105 + P["d_out"]), -4, "%.1f" % (105 + 2 * P["d_out"]), False)
    for (x, y) in G.BUMPS:
        v1.text((x, y), "o", TRAY, "mm", True)
    for nm, ax, n, e, ct in G.SITES:
        x, y = (e + n * 2.2, ct) if ax == "x" else (ct, e + n * 2.2)
        v1.text((x, y), nm, TRAY, "mm", True)
    for (x, y) in G.MOUNTS:
        v1.text((x, y), "M2", INK, "mm", True)
    v1.text((35, P["tower_y"]), "hang\nhole 3.0", INK, "mm", True)
    v2 = View(s, 1750, 80 + 118 * k, k, -6, -6)
    v2.grid(76, 116)
    v2.segs(slice_mesh(lid, 2, zr + 5.013), LID, 3)
    v2.segs(slice_mesh(lid, 2, zl - 0.4), LID, 2)
    v2.text((-5, 114.5), "LID  slices z=%.1f (skirt, slits, windows) and z=%.1f (plate top: fingers, button)" % (zr + 5, zl - 0.4), LID)
    v2.dim((-P["d_out"], 100), (70 + P["d_out"], 100), 6, "%.1f" % (70 + 2 * P["d_out"]), True)
    v2.text((G.SW1[0], G.SW1[1]), "SW1", LID, "mm", True)
    for i, (xb, yb, d) in enumerate(G.FINGERS_B, 1):
        x, y = G.xc(xb), G.yc(yb + d * G.FINGER_L)
        v2.text((x, y), "F%d" % i, LID, "mm", True)
    s.save(os.path.join(out, "D1_plan_views.png"))

    # ---------------------------------------------------------------- sheet 2: sections
    s = Sheet(W, H, "D2  Sections: A-A through the trunk (plane x=35), B-B through snaps S1/S2 (plane y=8)")
    EPS = 0.013                                   # slice just off the symmetry planes so no vertex is hit exactly
    k = 20.0
    a = View(s, 150, 760, k, -8, 0)               # A-A: horizontal axis y, vertical z
    a.grid(135, 24, 5)
    a.segs(slice_mesh(tray, 0, 35.0 + EPS), TRAY, 3)
    a.segs(slice_mesh(lid, 0, 35.0 + EPS), LID, 3)
    a.text((-7, 25.2), "A-A  plane x=35 (horizontal axis = y: trunk bottom at left, hang tower at right; tray blue, lid orange)", INK)
    a.dim((-P["d_out"], 0), (-P["d_out"], zl), -2.0, "%.1f" % zl, False)
    xr = 119
    a.dim((xr, 0), (xr, P["tf"]), 3, "front wall %.1f" % P["tf"], False, True)
    a.dim((xr, P["tf"]), (xr, zt), 3, "clear height %.1f" % (zt - P["tf"]), False, True)
    a.dim((xr, zt), (xr, zl), 3, "plate %.1f" % P["tl"], False, True)
    a.dim((xr + 14, zr), (xr + 14, zt), 3, "skirt / rabbet %.1f" % P["skirt_h"], False, True)
    a.dim((xr + 14, P["z_rim"]), (xr + 14, zt), -4, "rim-lid air %.1f" % (zt - P["z_rim"]), False, True)
    kb = 40.0
    b = View(s, 300, 1960, kb, 14, 0)
    b.grid(56, 24, 5)
    b.segs(slice_mesh(tray, 1, 8.0 + EPS), TRAY, 3)
    b.segs(slice_mesh(lid, 1, 8.0 + EPS), LID, 3)
    b.text((14.5, 25.2), "B-B  plane y=8 (trunk, snaps S2 left / S1 right; horizontal axis = x)", INK)
    xo, xk, xrf, xw = 22 - P["d_out"], 22 - P["d_skin"], 22 - P["d_rab"], 22 - P["d_cav"]
    b.dim((xo, zl), (xk, zl), 1.6, "skirt %.2f" % (P["d_out"] - P["d_skin"]), True, True)
    b.dim((xk, zl), (xrf, zl), 3.4, "gap %.2f" % P["skirt_gap"], True, True)
    b.dim((xrf, zl), (xw, zl), 5.2, "tray wall %.2f" % (P["d_rab"] - P["d_cav"]), True, True)
    z0 = G.SN_Z0()
    b.dim((15.2, z0), (15.2, z0 + G.SN_H), -0.0, "snap bump %.1f" % G.SN_H, False, True)
    b.dim((15.2, 0), (15.2, P["tf"]), -0.0, "front wall %.1f" % P["tf"], False, True)
    b.dim((15.2, zr), (15.2, zt), -1.8, "rabbet %.1f" % P["skirt_h"], False, True)
    b.text((31, 10.2), "snap: bump %.2f proud, engagement %.2f, ramps top %.0f / bottom %.0f deg from z, recess %.2f deep (all mesh)" % (
        M["bump_proud"], M["engagement"], M["ramp_top_deg"], M["ramp_bot_deg"], G.SN_DEPTH), INK, "mm", True)
    b.text((31, 12), "cavity: board edge + %.2f per side" % P["d_cav"], INK, "mm", True)
    s.save(os.path.join(out, "D2_sections.png"))

    # ---------------------------------------------------------------- sheet 3: details (three clipped panels)
    z0 = G.SN_Z0()
    s = Sheet(W, H, "D3  Details (plan slices, each panel clipped): spring finger F2, button SW1, snap S1")
    PY0, PY1 = 160, 2120
    panels = [(60, 1080), (1110, 2130), (2160, 3240)]
    for (x0, x1) in panels:
        s.d.rectangle([x0, PY0, x1, PY1], outline=INK, width=2)
    xf, yf = G.xc(G.FINGERS_B[1][0]), G.yc(G.FINGERS_B[1][1])
    k = 60.0
    f = View(s, (panels[0][0] + panels[0][1]) // 2, PY1 - 60, k, xf, yf - 2.0, (panels[0][0], PY0, panels[0][1], PY1))
    f.segs(slice_mesh(lid, 2, zl - 0.4), LID, 3)
    f.segs(slice_mesh(lid, 2, zt + 0.5), (120, 120, 120), 1)
    s.d.text((panels[0][0] + 20, PY0 + 12), "F2 finger, slice z=%.1f (orange: plate top, thinned area) and z=%.1f (grey: web level)" % (zl - 0.4, zt + 0.5), font=s.fs, fill=LID)
    s.d.text((panels[0][0] + 20, PY0 + 40), "MESH: web %.1f wide, opening %.1f wide, root to cone %.1f; web %.1f thick (pocket from outside)" % (
        M["finger_web_w"], M["finger_opening_w"], M.get("finger_root_to_cone", float("nan")), G.FINGER_T), font=s.fs, fill=LID)
    f.dim((xf - G.FINGER_W / 2, yf + 6), (xf + G.FINGER_W / 2, yf + 6), 1.0, "web %.1f" % M["finger_web_w"], True, True)
    f.dim((xf - 3.3, yf - 1.0), (xf + 3.3, yf - 1.0), -1.0, "opening %.1f" % M["finger_opening_w"], True, True)
    f.dim((xf + 4.2, yf + 0.8), (xf + 4.2, yf + 0.8 + (G.FINGER_L - 0.8)), 1.5, "%.1f root to cone" % (G.FINGER_L - 0.8), False, True)
    xs, ys = G.SW1
    k = 50.0
    g = View(s, (panels[1][0] + panels[1][1]) // 2, PY1 - 60, k, xs, ys - 4.0, (panels[1][0], PY0, panels[1][1], PY1))
    g.segs(slice_mesh(lid, 2, zl - 0.4), LID, 3)
    s.d.text((panels[1][0] + 20, PY0 + 12), "SW1 button, slice z=%.1f: membrane %.1f, tab 4.6 wide, slits %.1f, relief dia 1.6, hinge round R1.0" % (zl - 0.4, zl - P["z_pock_top"], G.SLIT), font=s.fs, fill=LID)
    g.dim((xs, ys), (xs, 30.4), 4.0, "post to hinge %.1f" % (30.4 - ys), False, True)
    g.dim((xs - 2.3, ys - 1.0), (xs + 2.3, ys - 1.0), -1.0, "tab 4.6", True, True)
    e, ct = 48.0, G.SITES[0][4]
    k = 60.0
    h = View(s, (panels[2][0] + panels[2][1]) // 2, PY1 - 60, k, e + 2.0, ct - 9.0, (panels[2][0], PY0, panels[2][1], PY1))
    h.segs(slice_mesh(tray, 2, z0 + 1.213), TRAY, 3)
    h.segs(slice_mesh(lid, 2, z0 + 1.213), LID, 3)
    s.d.text((panels[2][0] + 20, PY0 + 12), "S1 snap, slice z=%.1f through the bump (tray blue, lid orange)" % (z0 + 1.2), font=s.fs, fill=INK)
    s.d.text((panels[2][0] + 20, PY0 + 40), "tab 6 wide between %.1f slits; bump %.2f proud (mesh); recess %.2f deep" % (G.SLIT, M["bump_proud"], G.SN_DEPTH), font=s.fs, fill=INK)
    h.dim((e + P["d_out"], ct - 3), (e + P["d_out"] + 0.0, ct + 3), 1.0, "tab 6.0", False, True)
    s.save(os.path.join(out, "D3_details.png"))

    # ---------------------------------------------------------------- sheet 4: snap section S2 (full tab and hook detail)
    s = Sheet(W, H, "D4  Snap S2 section (plane y=8): full tab (left) and hook / bump detail (right), x and z in mm")
    for (x0, x1) in ((60, 760), (800, 3240)):
        s.d.rectangle([x0, 140, x1, 2200], outline=INK, width=2)
    ka = 60.0
    t1 = View(s, 130, 2150, ka, 17.4, 3.8, (60, 140, 760, 2200))
    t1.segs(slice_mesh(tray, 1, 8.013), TRAY, 3)
    t1.segs(slice_mesh(lid, 1, 8.013), LID, 3)
    s.d.text((70, 150), "tab full length (tray blue, lid orange)", font=s.fs, fill=INK)
    xo, xk = 22 - P["d_out"], 22 - P["d_skin"]
    t1.dim((xo, 14.0), (xk, 14.0), 0.0, "", True, True)
    t1.text((xo + 0.05, 14.4), "tab %.2f" % M["tab_t"], DIM, "la", True)
    t1.text((xo + 0.05, 6.3), "skirt %.2f" % (P["d_out"] - P["d_skin"]), DIM, "la", True)
    t1.dim((17.55, P["z_rab"]), (17.55, zt), -0.0, "skirt %.1f" % P["skirt_h"], False, True)
    t1.text((xo - 0.05, G.SLIT_TOP()), "slit end z=%.1f (R%.2f)" % (G.SLIT_TOP(), G.SLIT_FILLET), DIM, "ra", True)
    t1.text((xo - 0.05, G.POCKET_Z0()), "pocket start z=%.1f (45 deg ramp)" % G.POCKET_Z0(), DIM, "ra", True)
    kd = 240.0
    d4 = View(s, 880, 2150, kd, 18.0, 3.9, (800, 140, 3240, 2200))
    d4.segs(slice_mesh(tray, 1, 8.013), TRAY, 4)
    d4.segs(slice_mesh(lid, 1, 8.013), LID, 4)
    s.d.text((810, 150), "hook and bump detail, 240 px/mm", font=s.fs, fill=INK)
    xf_ = 22 - P["d_rab"]
    tipx = M["bump_tip_x"]
    d4.dim((tipx, 7.9), (M["skirt_inner_x"], 7.9), 0.3, "engagement %.2f" % M["engagement"], True, True)
    d4.dim((M["recess_back_x"], 8.3), (tipx, 8.3), 0.3, "air %.2f" % (tipx - M["recess_back_x"]), True, True)
    d4.dim((M["skirt_inner_x"], 8.7), (xf_, 8.7), 0.3, "gap %.2f" % P["skirt_gap"], True, True)
    d4.dim((xo, 8.7), (M["recess_back_x"], 8.7), 0.3, "back wall %.2f" % (M["recess_back_x"] - xo), True, True)
    d4.dim((20.55, P["z_rab"]), (20.55, M["shoulder_z"]), 0.0, "shoulder %.2f" % (M["shoulder_z"] - P["z_rab"]), False, True)
    d4.dim((20.9, z0), (20.9, z0 + G.SN_H), 0.0, "bump %.1f (z %.1f..%.1f)" % (G.SN_H, z0, z0 + G.SN_H), False, True)
    d4.dim((20.9 + 0.45, P["z_rab"]), (20.9 + 0.45, M["recess_top_z"]), 0.0, "recess top z %.2f" % M["recess_top_z"], False, True)
    d4.text((18.1, 5.0), "bottom ramp %.1f deg, top ramp %.1f deg from z (mesh)" % (M["ramp_bot_deg"], M["ramp_top_deg"]), INK, "la", True)
    d4.text((18.1, 4.8), "seated preload %.2f mm (shoulder %.2f vs ramp contact %.2f)" % (G.SHOULDER_PRELOAD, G.SHOULDER_H, G._h_contact), INK, "la", True)
    s.save(os.path.join(out, "D4_snap_section.png"))
    print("written", sorted(os.listdir(out)))


if __name__ == "__main__":
    main()
