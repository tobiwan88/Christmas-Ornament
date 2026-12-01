#!/usr/bin/env python3
"""Mesh checks of the exported housing STLs (numpy + PIL only): manifold, volume, snap profile, thin walls, overhangs in the print orientation.

Everything is measured on the STL (what the printer gets), not read from the generator.
Usage: python3 check_stl.py [DIR]      (DIR holds tree01_tray.stl, tree01_lid.stl, tree01_spacer.stl; default hardware/housing/cad)
Frame: z = 0 outside of the tray front wall. Print: tray as exported (front wall down); lid flipped (plate down); spacers standing.
"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from draw_housing import load_stl, slice_mesh  # noqa: E402
import gen_housing as G  # noqa: E402

P = G.P


def manifold(tri):
    v = np.round(tri.reshape(-1, 3), 4)
    _, inv = np.unique(v, axis=0, return_inverse=True)
    idx = inv.reshape(-1, 3)
    e = np.sort(np.concatenate([idx[:, [0, 1]], idx[:, [1, 2]], idx[:, [2, 0]]]), axis=1)
    _, cnt = np.unique(e, axis=0, return_counts=True)
    return int((cnt != 2).sum()), len(cnt)


def volume(tri):
    a, b, c = tri[:, 0], tri[:, 1], tri[:, 2]
    return float(np.einsum("ij,ij->i", a, np.cross(b, c)).sum() / 6.0)


def overhang(tri, flip=False, thr_deg=55.0):
    """Area of down-facing faces (in the print orientation) by overhang angle from vertical: flat (>=89.5), steeper than thr, 45..thr."""
    n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    ar = 0.5 * np.linalg.norm(n, axis=1)
    nz = n[:, 2] / np.maximum(np.linalg.norm(n, axis=1), 1e-12)
    if flip:
        nz = -nz
    down = nz < 0
    ang = np.degrees(np.arcsin(np.clip(-nz, 0, 1)))        # 0 = vertical wall, 90 = flat ceiling
    zc = tri[:, :, 2].mean(axis=1)
    zc = (tri[:, :, 2].max() + tri[:, :, 2].min() - zc) if flip else zc
    flat = down & (ang >= 89.5)
    steep = down & (ang >= thr_deg) & (ang < 89.5)
    mid = down & (ang >= 45.0) & (ang < thr_deg)
    return dict(flat=ar[flat].sum(), steep=ar[steep].sum(), mid=ar[mid].sum(),
                flat_z=np.unique(np.round(zc[flat], 1)), steep_zc=(zc[steep].min() if steep.any() else None, zc[steep].max() if steep.any() else None))


def intervals(segs, z):
    """Material intervals along the first plane axis at height z of a (u, z) section: even-odd crossing of the segments."""
    xs = []
    for p, q in segs:
        if (p[1] - z) * (q[1] - z) < 0:
            t = (z - p[1]) / (q[1] - p[1])
            xs.append(p[0] + t * (q[0] - p[0]))
    xs.sort()
    return [(round(xs[i], 3), round(xs[i + 1], 3)) for i in range(0, len(xs) - 1, 2)]


def raster(segs, x0, y0, x1, y1, px):
    w, h = int((x1 - x0) / px) + 2, int((y1 - y0) / px) + 2
    # even-odd fill by scanline crossings
    img = np.zeros((h, w), dtype=bool)
    ys = y0 + (np.arange(h) + 0.5) * px
    cr = [[] for _ in range(h)]
    for p, q in segs:
        if p[1] == q[1]:
            continue
        a, b = (p, q) if p[1] < q[1] else (q, p)
        i0 = max(0, int(math.ceil((a[1] - y0) / px - 0.5)))
        i1 = min(h - 1, int(math.floor((b[1] - y0) / px - 0.5)))
        for i in range(i0, i1 + 1):
            y = ys[i]
            if a[1] <= y < b[1]:
                cr[i].append(a[0] + (y - a[1]) / (b[1] - a[1]) * (b[0] - a[0]))
    for i in range(h):
        c = sorted(cr[i])
        for j in range(0, len(c) - 1, 2):
            a = int(round((c[j] - x0) / px - 0.5))
            b = int(round((c[j + 1] - x0) / px - 0.5))
            img[i, max(a, 0):max(b, 0) + 1] = True
    return img


def dist(mask, rmax_px):
    """Chamfer distance (pixels) from every True pixel to the nearest False pixel, up to rmax_px."""
    d = np.where(mask, 1e9, 0.0)
    pad = np.pad(d, 1, constant_values=0.0)
    for _ in range(int(rmax_px) + 3):
        c = pad[1:-1, 1:-1]
        n = np.minimum.reduce([pad[:-2, 1:-1] + 1, pad[2:, 1:-1] + 1, pad[1:-1, :-2] + 1, pad[1:-1, 2:] + 1,
                               pad[:-2, :-2] + 1.4142, pad[:-2, 2:] + 1.4142, pad[2:, :-2] + 1.4142, pad[2:, 2:] + 1.4142])
        new = np.minimum(c, n)
        if np.array_equal(new, c):
            break
        pad[1:-1, 1:-1] = new
    return pad[1:-1, 1:-1]


def thin_regions(tri, z, wmin=1.15, px=0.05, box=None):
    """Material of the z slice thinner than wmin (opening by a disk of radius wmin/2): list of cluster centres (mm) with area."""
    segs = slice_mesh(tri, 2, z + 0.013)      # off the vertex planes: a slice through vertices leaves gaps and breaks the fill parity
    if not segs:
        return []
    x0, y0, x1, y1 = box or (-5.0, -8.0, 75.0, 120.0)
    m = raster(segs, x0, y0, x1, y1, px)
    r = wmin / 2 / px
    ero = dist(m, r + 2) >= r
    dil = dist(~ero, r + 2) <= r          # distance from the eroded set: pixels within r of it
    thin = m & ~dil
    ys, xs = np.nonzero(thin)
    if not len(ys):
        return []
    cell = 2.0
    keys = {}
    for yy, xx in zip(ys, xs):
        k = (int((x0 + xx * px) // cell), int((y0 + yy * px) // cell))
        keys.setdefault(k, 0)
        keys[k] += 1
    out = [((k[0] + 0.5) * cell, (k[1] + 0.5) * cell, n * px * px) for k, n in keys.items() if n * px * px >= 0.02]
    return sorted(out)


def snap_profile(tri_lid, tri_tray, site="S2"):
    """(x, z) sections through the trunk snaps at y = 8.013 (S1 at x = 48 + u, S2 at x = 22 - u)."""
    out = {}
    sl = slice_mesh(tri_lid, 1, 8.013)
    st = slice_mesh(tri_tray, 1, 8.013)
    zr = P["z_rab"]
    for tag, segs in (("lid", sl), ("tray", st)):
        rows = []
        for h in (0.5, 1.0, 1.3, 1.4, 1.5, 1.6, 2.0, 3.0, 3.6, 3.8, 4.5, 6.0, 9.0, 12.0, 14.0, 14.9):
            z = zr + h
            iv = [(a, b) for a, b in intervals(segs, z) if 17.0 < a < 22.5 and b < 22.6]
            rows.append((round(h, 2), round(z, 2), iv))
        out[tag] = rows
    return out


def main():
    d = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "cad")
    tray = load_stl(os.path.join(d, "tree01_tray.stl"))
    lid = load_stl(os.path.join(d, "tree01_lid.stl"))
    sp = load_stl(os.path.join(d, "tree01_spacer.stl"))
    for nm, t in (("tray", tray), ("lid", lid), ("spacer", sp)):
        bad, n = manifold(t)
        lo, hi = t.reshape(-1, 3).min(0), t.reshape(-1, 3).max(0)
        print("%-6s triangles %d  non-manifold edges %d of %d  volume %.1f mm3  bbox %s .. %s" % (nm, len(t), bad, n, volume(t), np.round(lo, 2), np.round(hi, 2)))
    for nm, t, fl in (("tray (front wall down)", tray, False), ("lid (flipped, plate down)", lid, True)):
        o = overhang(t, fl)
        print("overhang %-26s flat ceilings %.1f mm2 at z(print) %s; steeper than 55 deg (not flat) %.2f mm2 %s; 45..55 deg %.2f mm2" % (
            nm, o["flat"], o["flat_z"][:12], o["steep"], o["steep_zc"], o["mid"]))
    print("\nsnap profile at y = 8.013 (S2 side, x in mm; intervals are material along x at height h above the ledge)")
    pr = snap_profile(lid, tray)
    for tag in ("tray", "lid"):
        print(" ", tag)
        for h, z, iv in pr[tag]:
            print("    h %.2f z %.2f  %s" % (h, z, iv))
    print("\nthin regions (< 1.2 mm), cluster centres (x, y) mm, area mm2")
    for nm, t, zs in (("tray", tray, (1.0, 2.5, 3.0, 4.5, 8.0, 12.0, 18.5)), ("lid", lid, (4.5, 5.6, 8.0, 12.0, 17.0, 19.5, 20.3, 21.3))):
        for z in zs:
            tr = thin_regions(t, z)
            tot = sum(a for _, _, a in tr)
            print("  %s z %.1f: %d clusters, %.1f mm2 %s" % (nm, z, len(tr), tot, [(round(x, 1), round(y, 1), round(a, 2)) for x, y, a in tr[:14]]))


if __name__ == "__main__":
    main()
