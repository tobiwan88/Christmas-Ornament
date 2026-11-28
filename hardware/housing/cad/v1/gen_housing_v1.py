#!/usr/bin/env python3
"""Generator of the SolidCraft build steps for the TREE-01 housing (tray + snap lid + 2 spacers).

Single source of the outline: hardware/gen/tree_outline.py (board outline, mount holes, hang hole, SW1).
Writes JSON step files (for the SolidCraft `batch` tool, argument `path`) and prints the numbers the checks use.

Housing CAD frame (mm): z = 0 is the OUTSIDE of the front wall (board B side, LEDs of B face -z); the stack grows to +z,
the lid is at the back (board A side).  x_cad = 70 - x_board, y_cad = 105 - y_board, so the view from +z (looking down)
is the BACK view with the tip up and the front view is seen from -z.  The outline is symmetric about x = 35.
Only the USB-C opening and the programming pads are not symmetric (x_board 48 -> x_cad 22).

Usage: python3 gen_housing.py OUTDIR
"""
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "gen"))
import tree_outline as T  # noqa: E402

# ------------------------------------------------------------------------------------------------ parameters
P = dict(
    c=0.25,            # in-plane clearance board edge -> cavity wall
    wall=2.0,          # wall thickness outside the cavity (front wall is tf)
    rabbet=1.0,        # depth of the step on the tray's outside where the lid skirt sits
    skirt_gap=0.15,    # air between the tray rabbet face and the lid skirt
    tf=1.5,            # front wall thickness (light path of board B's LEDs)
    cav_h=15.7,        # clear height inside: front wall inner face to the lid's underside
    tl=2.6,            # lid plate thickness (room for the thin nut, screw tip and SW1 above board A)
    skirt_h=6.0,       # lid skirt height (snap tabs live here)
    bump_d=2.0, bump_h=1.0,       # crush bumps on both inner faces
    pocket_d=5.4,      # screw head / nut pockets
    sw1_post_tip=18.5,  # z of the button post tip (switch top is at about 18.35 .. 18.5)
    spacer_od=4.8, spacer_id=2.4, spacer_l=12.0,
)
P["d_cav"] = P["c"]
P["d_out"] = P["c"] + P["wall"]
P["d_rab"] = P["d_out"] - P["rabbet"]
P["d_skin"] = P["d_rab"] + P["skirt_gap"]
P["zt"] = P["tf"] + P["cav_h"]            # tray rim / underside of the lid plate
P["zl"] = P["zt"] + P["tl"]               # top of the lid
P["z_rab"] = P["zt"] - P["skirt_h"]       # rabbet and skirt bottom
P["z_pock_top"] = P["zt"] + 1.6           # ceiling of nut / switch pockets (1.0 mm of lid above)
# stack position when the crush bumps are compressed by 0.15 mm each side
P["zB_out"] = P["tf"] + P["bump_h"] - 0.15   # board B outer face
P["zA_out"] = P["zB_out"] + 14.0             # board A outer face


def xc(xb):
    return 70.0 - xb


def yc(yb):
    return 105.0 - yb


def r5(v):
    return round(v + 0.0, 4)


def C(p):
    return (r5(xc(p[0])), r5(yc(p[1])))


# ------------------------------------------------------------------------------------------------ 2D offsets
def _ccw(poly):
    a = 0.5 * sum(poly[i][0] * poly[(i + 1) % len(poly)][1] - poly[(i + 1) % len(poly)][0] * poly[i][1]
                  for i in range(len(poly)))
    return poly if a > 0 else poly[::-1]


def sharp_poly():
    return _ccw([C(p) for p in T.OUTLINE_SHARP])


def offset_sharp(d):
    """Outward offset of the sharp outline by d: arcs round the convex vertices, mitre at the reflex ones.
    Returns segments [('L', a, b) | ('A', a, mid, b)] forming a closed chain."""
    v = sharp_poly()
    n = len(v)
    items = []   # per vertex: (start, end, arc_mid or None)
    for i in range(n):
        p, c, q = v[i - 1], v[i], v[(i + 1) % n]
        e1 = (c[0] - p[0], c[1] - p[1])
        e2 = (q[0] - c[0], q[1] - c[1])
        l1, l2 = math.hypot(*e1), math.hypot(*e2)
        n1 = (e1[1] / l1, -e1[0] / l1)       # outward normal (right side of a CCW polygon)
        n2 = (e2[1] / l2, -e2[0] / l2)
        cross = e1[0] * e2[1] - e1[1] * e2[0]
        if cross > 0:   # convex: arc about the vertex
            s = (r5(c[0] + d * n1[0]), r5(c[1] + d * n1[1]))
            e = (r5(c[0] + d * n2[0]), r5(c[1] + d * n2[1]))
            bx, by = n1[0] + n2[0], n1[1] + n2[1]
            bl = math.hypot(bx, by)
            m = (r5(c[0] + d * bx / bl), r5(c[1] + d * by / bl))
            items.append((s, e, m))
        else:           # reflex: mitre point
            k = d / (1 + n1[0] * n2[0] + n1[1] * n2[1])
            pt = (r5(c[0] + k * (n1[0] + n2[0])), r5(c[1] + k * (n1[1] + n2[1])))
            items.append((pt, pt, None))
    segs = []
    for i in range(n):
        s, e, m = items[i]
        if m:
            segs.append(("A", s, m, e))
        nxt = items[(i + 1) % n]
        if e != nxt[0]:
            segs.append(("L", e, nxt[0]))
    return segs


def offset_filleted(d):
    """Outward offset (d < CONCAVE_R) of the real board outline (concave corners are R1.0 arcs, convex corners sharp)."""
    segs = T.outline_segments(T.CONCAVE_R)       # y-down board coordinates, clockwise on screen
    # convert to CAD, then to a CCW list of primitives
    prim = []
    for s in segs:
        if s[0] == "L":
            prim.append(["L", C(s[1]), C(s[2])])
        else:
            _, p0, pm, p1, ctr, r = s
            prim.append(["A", C(p0), C(pm), C(p1), C(ctr), r])
    # orientation: after the x and y flips the chain runs counter-clockwise or clockwise; make it CCW
    pts = []
    for s in prim:
        pts.append(s[1])
    area = 0.5 * sum(pts[i][0] * pts[(i + 1) % len(pts)][1] - pts[(i + 1) % len(pts)][0] * pts[i][1] for i in range(len(pts)))
    if area < 0:
        prim = [[s[0]] + ([s[2], s[1]] if s[0] == "L" else [s[3], s[2], s[1], s[4], s[5]]) for s in prim[::-1]]
    out = []
    m = len(prim)
    # offset each primitive; remember its end points
    off = []
    for s in prim:
        if s[0] == "L":
            a, b = s[1], s[2]
            dx, dy = b[0] - a[0], b[1] - a[1]
            L = math.hypot(dx, dy)
            nx, ny = dy / L, -dx / L
            off.append(["L", (a[0] + d * nx, a[1] + d * ny), (b[0] + d * nx, b[1] + d * ny)])
        else:
            a, mid, b, ctr, r = s[1], s[2], s[3], s[4], s[5]
            f = (r - d) / r
            sc = lambda p: (ctr[0] + (p[0] - ctr[0]) * f, ctr[1] + (p[1] - ctr[1]) * f)
            off.append(["A", sc(a), sc(mid), sc(b)])
    for i in range(m):
        cur, nxt = off[i], off[(i + 1) % m]
        out.append(cur)
        end = cur[-1]
        start = nxt[1]
        if math.hypot(end[0] - start[0], end[1] - start[1]) > 1e-3:
            # sharp convex vertex between two lines: arc about the original vertex
            v = prim[i][-1] if prim[i][0] == "L" else prim[i][3]
            v = prim[i][2] if prim[i][0] == "L" else prim[i][3]
            mx, my = (end[0] + start[0]) / 2 - v[0], (end[1] + start[1]) / 2 - v[1]
            ml = math.hypot(mx, my)
            out.append(["A", end, (v[0] + d * mx / ml, v[1] + d * my / ml), start])
    segs2 = []
    for s in out:
        if s[0] == "L":
            segs2.append(("L", tuple(r5(x) for x in s[1]), tuple(r5(x) for x in s[2])))
        else:
            segs2.append(("A",) + tuple(tuple(r5(x) for x in p) for p in s[1:4]))
    # snap the ends so that consecutive segments share exactly the same point values
    return _stitch(segs2)


def _stitch(segs):
    """Make the end of segment i equal the start of segment i+1 (values within 1e-3 are merged)."""
    n = len(segs)
    segs = [list(s) for s in segs]

    def start(s):
        return s[1]

    def end(s):
        return s[2] if s[0] == "L" else s[3]
    for i in range(n):
        nxt = segs[(i + 1) % n]
        e, s = end(segs[i]), start(nxt)
        assert math.hypot(e[0] - s[0], e[1] - s[1]) < 1e-3, ("gap in chain", i, e, s)
        if segs[i][0] == "L":
            segs[i][2] = s
        else:
            segs[i][3] = s
    return [tuple(s) for s in segs]


def loop_steps(segs, sketch):
    """Sketch commands drawing one closed chain."""
    cmds = []
    for s in segs:
        if s[0] == "L":
            cmds.append({"command": "sketch.line", "params": {"points": [list(s[1]), list(s[2])]}})
        else:
            cmds.append({"command": "sketch.arc.three_point",
                         "params": {"start": list(s[1]), "through": list(s[2]), "end": list(s[3])}})
    return cmds


def sketch_with_loops(name, z, loops):
    cmds = [{"command": "sketch.create", "params": {"plane": "XY", "offset": z, "name": name}}]
    for lp in loops:
        cmds += loop_steps(lp, name)
    cmds.append({"command": "sketch.finish", "params": {}})
    return cmds


def area_of(segs):
    pts = []
    for s in segs:
        if s[0] == "L":
            pts.append(s[1])
        else:
            a, m, b = s[1], s[2], s[3]
            pts += [a, m]
    return 0.5 * abs(sum(pts[i][0] * pts[(i + 1) % len(pts)][1] - pts[(i + 1) % len(pts)][0] * pts[i][1] for i in range(len(pts))))


# ------------------------------------------------------------------------------------------------ feature positions (CAD)
MOUNTS = [(r5(xc(x)), r5(yc(y))) for x, y in T.MOUNT_HOLES]
SW1 = (r5(xc(T.SW1_POS[0])), r5(yc(T.SW1_POS[1])))
HANG = (r5(xc(T.HANG_HOLE[0])), r5(yc(T.HANG_HOLE[1])))
# crush-bump centres (board coordinates), checked against LEDs, SW1, TC1 pads and mounts by check_bumps()
BUMPS_B = [(35, 11.5), (26, 46), (44, 46), (19, 62), (26, 98), (44, 98)]
BUMPS = [C(p) for p in BUMPS_B]
LEDS_B = [(35, 17.85), (31, 26), (41.9, 35), (23, 43), (47, 43), (17, 68), (35, 62), (53, 68)]   # same on A and B
TC1_B = (52, 62)


def check_bumps():
    rows = []
    poly = T.OUTLINE_POLY
    for p in BUMPS_B:
        inside = T.point_in_poly(p, poly)
        edge = T.dist_to_boundary(p, poly) if inside else -1
        led = min(math.hypot(p[0] - q[0], p[1] - q[1]) for q in LEDS_B)
        tc = math.hypot(p[0] - TC1_B[0], p[1] - TC1_B[1])
        sw = math.hypot(p[0] - T.SW1_POS[0], p[1] - T.SW1_POS[1])
        mh = min(math.hypot(p[0] - q[0], p[1] - q[1]) for q in T.MOUNT_HOLES)
        ok = inside and edge >= 2.0 and led >= 3.0 and tc >= 6.0 and sw >= 6.0 and mh >= 4.5
        rows.append((p, ok, "edge %.1f led %.1f tc1 %.1f sw1 %.1f mount %.1f" % (edge, led, tc, sw, mh)))
    return rows


def stage_tray(loops):
    c = []
    c += sketch_with_loops("TrayOuter", 0, [loops["d_out"]])
    c.append({"command": "solid.extrude", "params": {"sketch": "TrayOuter", "distance": P["zt"], "operation": "new", "name": "Tray"}})
    c += sketch_with_loops("Cavity", P["tf"], [loops["cav"]])
    c.append({"command": "solid.extrude", "params": {"sketch": "Cavity", "distance": P["zt"] + 1.0, "operation": "cut", "name": "CavityCut"}})
    c += sketch_with_loops("RabbetRing", P["z_rab"], [loops["cut_out"], loops["d_rab"]])
    c.append({"command": "solid.extrude", "params": {"sketch": "RabbetRing", "distance": P["skirt_h"] + 1.0, "operation": "cut", "name": "RabbetCut"}})
    return c


SITES = [("S1", "x", +1, 48.0, 8.0), ("S2", "x", -1, 22.0, 8.0), ("S3", "y", -1, 0.0, 35.0),
         ("S4", "y", -1, 29.0, 59.0), ("S5", "y", -1, 29.0, 11.0)]   # name, wall axis, outward sign, board edge, tangent centre (CAD)
WIN_W = 8.0


def _box(name, axis, n, e, c, u0, u1, t0, t1, z0, z1, op, target, extra=None):
    """Box between outward offsets u0..u1 from the board edge e, tangent c+t0..c+t1, z0..z1."""
    um = e + n * (u0 + u1) / 2
    du = abs(u1 - u0)
    tm = c + (t0 + t1) / 2
    dt = abs(t1 - t0)
    if axis == "x":
        ctr, L, W = [r5(um), r5(tm), r5((z0 + z1) / 2)], du, dt
    else:
        ctr, L, W = [r5(tm), r5(um), r5((z0 + z1) / 2)], dt, du
    p = {"length": r5(L), "width": r5(W), "height": r5(z1 - z0), "center": ctr, "operation": op, "targets": [target], "name": name}
    return {"command": "solid.box", "params": p}


def stage_lid_cuts():
    c = []
    for nm, ax, n, e, ct in SITES:
        c.append(_box(nm + "_win", ax, n, e, ct, 1.30, 1.75, -WIN_W / 2, WIN_W / 2, 12.5, 14.6, "cut", "Lid"))
        c.append(_box(nm + "_slitA", ax, n, e, ct, 1.30, 2.40, WIN_W / 2, WIN_W / 2 + 0.6, 11.0, 16.2, "cut", "Lid"))
        c.append(_box(nm + "_slitB", ax, n, e, ct, 1.30, 2.40, -WIN_W / 2 - 0.6, -WIN_W / 2, 11.0, 16.2, "cut", "Lid"))
    return c


def stage_tray_features():
    c = []
    for i, (x, y) in enumerate(BUMPS, 1):
        c.append({"command": "solid.cylinder", "params": {"diameter": P["bump_d"], "height": 1.2, "base": [x, y, 1.3], "operation": "join", "targets": ["Tray"], "name": "FrontBump%d" % i}})
    for i, (x, y) in enumerate(MOUNTS, 1):
        c.append({"command": "solid.cylinder", "params": {"diameter": P["pocket_d"], "height": 1.0, "base": [x, y, 0.9], "operation": "cut", "targets": ["Tray"], "name": "HeadPocket%d" % i}})
    for nm, ax, n, e, ct in SITES:
        c.append(_box(nm + "_bump", ax, n, e, ct, 1.15, 1.65, -WIN_W / 2, WIN_W / 2, 12.6, 14.4, "join", "Tray"))
        pick = [r5(e + n * 1.65), ct, 14.4] if ax == "x" else [ct, r5(e + n * 1.65), 14.4]
        c.append({"command": "solid.chamfer", "params": {"edges": [pick], "distance": 0.4, "body": "Tray", "name": nm + "_ramp"}})
    c.append({"command": "solid.cylinder", "params": {"diameter": 6.4, "height": P["zt"], "base": [35.0, 109.0, 0], "operation": "join", "targets": ["Tray"], "name": "HangTower"}})
    c.append({"command": "solid.cylinder", "params": {"diameter": 3.0, "height": P["zt"] + 2, "base": [35.0, 109.0, -1], "operation": "cut", "targets": ["Tray"], "name": "HangHole"}})
    return c


def stage_lid_features():
    c = []
    for i, (x, y) in enumerate(BUMPS, 1):
        c.append({"command": "solid.cylinder", "params": {"diameter": P["bump_d"], "height": 1.2, "base": [x, y, 16.2], "operation": "join", "targets": ["Lid"], "name": "BackBump%d" % i}})
    for i, (x, y) in enumerate(MOUNTS, 1):
        c.append({"command": "solid.cylinder", "params": {"diameter": P["pocket_d"], "height": 1.8, "base": [x, y, 17.0], "operation": "cut", "targets": ["Lid"], "name": "NutPocket%d" % i}})
    yb0, yb1 = 78.0, 93.4
    y0, y1 = r5(yc(yb1)), r5(yc(yb0))
    c.append({"command": "solid.box", "params": {"length": 7.0, "width": r5(y1 - y0), "height": 1.8, "center": [SW1[0], r5((y0 + y1) / 2), 17.9], "operation": "cut", "targets": ["Lid"], "name": "SwPocket"}})
    c.append({"command": "solid.box", "params": {"length": 0.6, "width": 13.0, "height": 1.2, "center": [r5(SW1[0] - 2.6), 19.5, 19.3], "operation": "cut", "targets": ["Lid"], "name": "BtnSlitL"}})
    c.append({"command": "solid.box", "params": {"length": 0.6, "width": 13.0, "height": 1.2, "center": [r5(SW1[0] + 2.6), 19.5, 19.3], "operation": "cut", "targets": ["Lid"], "name": "BtnSlitR"}})
    c.append({"command": "solid.box", "params": {"length": 5.8, "width": 0.6, "height": 1.2, "center": [SW1[0], 12.7, 19.3], "operation": "cut", "targets": ["Lid"], "name": "BtnSlitEnd"}})
    c.append({"command": "solid.cylinder", "params": {"diameter": 2.0, "height": 0.5, "base": [SW1[0], SW1[1], P["sw1_post_tip"]], "operation": "join", "targets": ["Lid"], "name": "BtnPost"}})
    c.append({"command": "solid.cylinder", "params": {"diameter": 6.8, "height": 11.0, "base": [35.0, 109.0, 10.0], "operation": "cut", "targets": ["Lid"], "name": "TowerClear"}})
    c.append({"command": "solid.box", "params": {"length": 10.0, "width": 3.0, "height": P["tl"], "center": [35.0, -3.25, 18.5], "operation": "join", "targets": ["Lid"], "name": "PryTab"}})
    return c


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    for p, ok, txt in check_bumps():
        print("bump", p, "OK" if ok else "FAIL", txt)
        assert ok
    loops = {k: (offset_filleted(P["d_cav"]) if k == "cav" else offset_sharp(P[k])) for k in ("cav", "d_rab", "d_skin", "d_out")}
    loops["cut_out"] = offset_sharp(P["d_out"] + 1.0)
    for k, s in loops.items():
        print("loop", k, "segments", len(s), "area %.1f" % area_of(s))
    with open(os.path.join(out, "loops.json"), "w") as f:
        json.dump({k: [list(map(lambda x: x, s)) for s in v] for k, v in loops.items()}, f)
    json.dump(P, open(os.path.join(out, "params.json"), "w"), indent=1)
    json.dump(stage_tray(loops), open(os.path.join(out, "stage1_tray.json"), "w"))
    json.dump(stage_lid_cuts(), open(os.path.join(out, "stage3_lidcuts.json"), "w"))
    json.dump(stage_tray_features(), open(os.path.join(out, "stage4_trayfeat.json"), "w"))
    json.dump(stage_lid_features(), open(os.path.join(out, "stage5_lidfeat.json"), "w"))


if __name__ == "__main__":
    main()
