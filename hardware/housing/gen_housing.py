#!/usr/bin/env python3
"""Generator of the SolidCraft build steps for the TREE-01 housing v4 (tray + snap lid + 2 spacers).

v4 = v3 + the accepted findings of the independent DFM review (see HOUSING.md section 4).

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
    c=0.30,            # in-plane clearance board edge -> cavity wall (review: 0.25 too tight for routed-outline and print tolerance)
    wall=3.45,         # wall thickness outside the cavity: tray rabbet wall 1.60 + gap 0.25 + lid skirt 1.60 (4 perimeters of 0.4 mm)
    rabbet=1.85,       # radial depth of the step on the tray's outside (d_out - d_rab); tray wall left above the cavity = d_rab - c = 1.60
    skirt_gap=0.30,    # air between the tray rabbet face and the lid skirt (DFM F11: 0.30 for a sliding fit); the skirt gives the 0.05 (1.55)
    tf=1.6,            # front wall thickness (light path of board B's LEDs)
    bump_h=1.6,        # front crush cone height (screw heads, 1.3 mm, live in this gap: no pockets in the wall)
    bump_d=2.4,        # cone base diameter
    bump_tip=0.8,      # 45 degree chamfer on the cone: tip diameter 0.8 (DFM F7; was 0.4), height unchanged
    crush=0.0,         # front cones are rigid points: board B rests on their tips (no interference, no force)
    back_gap=1.9,      # A outer face -> lid underside, nominal (stack +0.4 still clears the nut by 0.3)
    finger_crush=0.40, # nominal deflection of the 3 lid spring fingers (range 0.0 .. 0.8 mm over the stack tolerance +-0.4)
    tl=2.6,            # lid plate thickness
    z_rab=4.0,         # rabbet ledge z (tray) = skirt bottom (lid), 25 layers; lower than v3 (8.1) = longer snap beam (DFM F1: stress)
    z_rim=19.0,        # tray rim z (95 layers); the lid plate underside is 0.1 above it, the lid seats on the ledge only (DFM F6)
    tip_pocket_d=3.0, tip_pocket_depth=0.9,   # screw tip pockets in the lid (plate left: 1.7)
    sw1_post_gap=0.55,  # air between the button post and the switch top (stack +0.4 must not pre-press the switch)
    sw1_top=2.0,        # switch height above board A (part name HX 3x4x2, not a datasheet value)
    spacer_od=4.9, spacer_id=2.5, spacer_l=12.0,   # DFM F8: ID 2.5 (prints about 2.3), OD 4.9 keeps the 1.2 wall (3 lines); keep-out is 5.0
    tower_d=8.2, tower_y=109.55,  # hang tower (CAD y); hole 3.0 (2.6 mm ring wall), 0.5 chamfers on the hole
)
P["d_cav"] = P["c"]
P["d_out"] = P["c"] + P["wall"]
P["d_rab"] = P["d_out"] - P["rabbet"]
P["d_skin"] = P["d_rab"] + P["skirt_gap"]
P["zB_out"] = P["tf"] + P["bump_h"] - P["crush"]     # board B outer face
P["zA_out"] = P["zB_out"] + 14.0                      # board A outer face
P["zt"] = round(P["zA_out"] + P["back_gap"], 4)       # tray rim / underside of the lid plate
P["cav_h"] = round(P["zt"] - P["tf"], 4)
P["zl"] = P["zt"] + P["tl"]                           # top of the lid
P["skirt_h"] = round(P["zt"] - P["z_rab"], 4)         # lid skirt height: underside of the plate to the skirt bottom
P["z_pock_top"] = P["zt"] + 1.6                       # ceiling of the switch pocket (membrane 1.0 = 5 layers of 0.2; DFM F5)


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
# front cone centres (board coordinates), checked against LEDs, SW1, TC1 pads and mounts by check_bumps()
BUMPS_B = [(35, 11.5), (26, 46), (44, 46), (19, 62), (26, 98), (44, 98)]
BUMPS = [C(p) for p in BUMPS_B]
# lid spring fingers: (x_board, y_board of the root, direction of the finger in board y), length root -> cone 9.0
SLIT = 0.8   # every slit (FDM 0.4 nozzle; review round 2 asked for 0.8 to 1.0)
FINGER_L, FINGER_W, FINGER_SLIT, FINGER_T = 13.0, 5.0, SLIT, 1.0
FINGERS_B = [(18.0, 60.0, +1), (36.0, 28.0, -1), (51.0, 60.0, +1)]
LEDS_B = [(35, 17.85), (31, 26), (41.9, 35), (23, 43), (47, 43), (17, 68), (35, 62), (53, 68)]   # same on A and B
TC1_B = (52, 62)


def finger_cones_b():
    return [(x, y + d * FINGER_L) for x, y, d in FINGERS_B]


def _ok_point(p, poly, bump=True):
    inside = T.point_in_poly(p, poly)
    edge = T.dist_to_boundary(p, poly) if inside else -1
    led = min(math.hypot(p[0] - q[0], p[1] - q[1]) for q in LEDS_B)
    tc = math.hypot(p[0] - TC1_B[0], p[1] - TC1_B[1])
    sw = math.hypot(p[0] - T.SW1_POS[0], p[1] - T.SW1_POS[1])
    mh = min(math.hypot(p[0] - q[0], p[1] - q[1]) for q in T.MOUNT_HOLES)
    ok = inside and edge >= 2.0 and led >= 3.0 and tc >= 6.0 and sw >= 6.0 and mh >= 4.5
    return ok, "edge %.1f led %.1f tc1 %.1f sw1 %.1f mount %.1f" % (edge, led, tc, sw, mh)


def check_bumps():
    poly = T.OUTLINE_POLY
    rows = []
    for p in BUMPS_B + finger_cones_b():
        ok, txt = _ok_point(p, poly)
        rows.append((p, ok, txt))
    # finger footprints: inside the outline by 1 mm, clear of the mounts (3.5) and of the switch window
    hw = FINGER_W / 2 + FINGER_SLIT
    for x, y, d in FINGERS_B:
        bad = []
        for i in range(0, int((FINGER_L + 1.5 + FINGER_SLIT) / 0.5) + 1):
            yy = y + d * 0.5 * i
            for dx in (-hw, 0, hw):
                q = (x + dx, yy)
                if not (T.point_in_poly(q, poly) and T.dist_to_boundary(q, poly) >= 1.0):
                    bad.append(("edge", q))
                if min(math.hypot(q[0] - m[0], q[1] - m[1]) for m in T.MOUNT_HOLES) < 3.5:
                    bad.append(("mount", q))
                if 27 <= q[0] <= 43 and 72 <= q[1] <= 98:
                    bad.append(("sw1", q))
        rows.append(((x, y), not bad, "finger footprint %s" % (bad[:2] or "clear")))
    return rows


# ------------------------------------------------------------------------------------------------ helpers
def box3(name, x0, x1, y0, y1, z0, z1, op, target):
    p = {"length": r5(abs(x1 - x0)), "width": r5(abs(y1 - y0)), "height": r5(abs(z1 - z0)),
         "center": [r5((x0 + x1) / 2), r5((y0 + y1) / 2), r5((z0 + z1) / 2)], "operation": op, "name": name}
    if target:
        p["targets"] = [target]
    return {"command": "solid.box", "params": p}


def cyl(name, x, y, z0, d, h, op, target, extra=None):
    p = {"diameter": d, "height": r5(h), "base": [r5(x), r5(y), r5(z0)], "operation": op, "name": name}
    if target:
        p["targets"] = [target]
    return {"command": "solid.cylinder", "params": p}


WIN_W = 6.0
SITES = [("S1", "x", +1, 48.0, 8.0), ("S2", "x", -1, 22.0, 8.0),
         ("S4", "y", -1, 29.0, 59.0), ("S5", "y", -1, 29.0, 11.0)]   # name, wall axis, outward sign, board edge, tangent centre (CAD)
SN_Z0 = lambda: P["z_rab"] + 1.2         # tray snap bump z range (SN_H high, ramps top and bottom)
SN_H = 2.4
SN_PROUD = 0.55                          # bump height above the rabbet face; engagement e = PROUD - skirt_gap = 0.25 (DFM F2: 0.25 to 0.30)
SN_TOP_R, SN_TOP_Z = 0.45, 0.78          # lead-in (assembly): 30 degrees from z, land 0.10
SN_BOT_R, SN_BOT_Z = 0.45, 0.45          # release ramp (opening): 45 degrees from z, also no overhang over 45 degrees
SN_DEPTH = SN_PROUD - P["skirt_gap"] + 0.10   # recess depth beyond the skirt's inner face: engagement + 0.10 air (0.35)
SHOULDER_H = 1.45                        # lid hook shoulder (recess bottom) above the skirt bottom; the bump's lower ramp meets the skirt inner face at 1.40
TAB_T = 1.2                              # snap tab thickness (skirt 1.55 thinned from its OUTER face by 0.35; DFM F1)
SLIT_TOP = lambda: P["zt"] + 0.8         # slits end 0.8 above the plate underside (DFM F1: z = 19.9), end rounded with a 0.38 fillet
SLIT_FILLET = 0.38
POCKET_Z0 = lambda: P["z_rab"] + 3.9     # lower end of the outer thinning pocket of the tab (above the recess; 45 degree ramp up to the floor)
# seated deflection of the tab: the lip's inner top corner sits on the bump's lower ramp
_h_contact = 1.2 + (P["skirt_gap"] - (SN_PROUD - SN_BOT_R)) * SN_BOT_Z / SN_BOT_R
SHOULDER_PRELOAD = round(max(0.0, (SHOULDER_H - _h_contact)) * SN_BOT_R / SN_BOT_Z, 4)


def _snap_box(name, ax, n, e, ct, u0, u1, t0, t1, z0, z1, op, target):
    um = e + n * (u0 + u1) / 2
    du = abs(u1 - u0)
    tm = ct + (t0 + t1) / 2
    dt = abs(t1 - t0)
    if ax == "x":
        return box3(name, um - du / 2, um + du / 2, tm - dt / 2, tm + dt / 2, z0, z1, op, target)
    return box3(name, tm - dt / 2, tm + dt / 2, um - du / 2, um + du / 2, z0, z1, op, target)


def stage1_bodies(loops):
    """Tray and Lid as two bodies from the same outer outline."""
    c = []
    c += sketch_with_loops("TrayOuter", 0, [loops["d_out"]])
    c.append({"command": "solid.extrude", "params": {"sketch": "TrayOuter", "distance": P["z_rim"], "operation": "new", "body_name": "Tray", "name": "Tray"}})
    c += sketch_with_loops("Cavity", P["tf"], [loops["cav"]])
    c.append({"command": "solid.extrude", "params": {"sketch": "Cavity", "distance": P["zt"] + 1.0, "operation": "cut", "targets": ["Tray"], "name": "CavityCut"}})
    c.append({"command": "solid.extrude", "params": {"sketch": "TrayOuter", "start_offset": P["z_rab"], "distance": P["skirt_h"], "operation": "new", "body_name": "RabbetTool", "name": "RabbetSlab"}})
    c += sketch_with_loops("Rab", P["z_rab"], [loops["d_rab"]])
    c.append({"command": "solid.extrude", "params": {"sketch": "Rab", "distance": P["skirt_h"] + 0.5, "operation": "cut", "targets": ["RabbetTool"], "name": "RingMake"}})
    c.append({"command": "solid.combine", "params": {"target": "Tray", "tools": ["RabbetTool"], "operation": "cut", "name": "Combine1"}})
    c.append({"command": "solid.extrude", "params": {"sketch": "TrayOuter", "start_offset": P["z_rab"], "distance": round(P["zl"] - P["z_rab"], 4), "operation": "new", "body_name": "Lid", "name": "LidSlab"}})
    c += sketch_with_loops("Skin", P["z_rab"], [loops["d_skin"]])
    c.append({"command": "solid.extrude", "params": {"sketch": "Skin", "distance": P["skirt_h"], "operation": "cut", "targets": ["Lid"], "name": "SkirtHollow"}})
    return c


def stage_lid_cuts():
    c = []
    z_lo = P["z_rab"] + SHOULDER_H
    z_hi = SN_Z0() + SN_H + 0.1
    dep = (P["d_out"] - P["d_skin"]) - TAB_T          # outer pocket depth (0.35)
    for nm, ax, n, e, ct in SITES:
        # hook recess in the skirt's inner face
        c.append(_snap_box(nm + "_win", ax, n, e, ct, P["d_skin"] - 0.1, P["d_skin"] + SN_DEPTH, -WIN_W / 2, WIN_W / 2, z_lo, z_hi, "cut", "Lid"))
        # outer thinning pocket: its own tool body so that the lower end gets a 45 degree ramp (print: lid plate down, no overhang over 55)
        tool = nm + "_pktTool"
        c.append(_snap_box(tool, ax, n, e, ct, P["d_out"] - dep, P["d_out"] + 0.3, -WIN_W / 2, WIN_W / 2, POCKET_Z0(), P["zt"], "new", None))
        c[-1]["params"]["body_name"] = tool
        uf = P["d_out"] - dep
        pk = [r5(e + n * uf), ct, POCKET_Z0()] if ax == "x" else [ct, r5(e + n * uf), POCKET_Z0()]
        c.append({"command": "solid.chamfer", "params": {"edges": [pk], "distance": dep - 0.005, "body": tool, "name": nm + "_pktRamp"}})
        c.append({"command": "solid.combine", "params": {"target": "Lid", "tools": [tool], "operation": "cut", "name": nm + "_pkt"}})
        for sgn, tag in ((1, "A"), (-1, "B")):
            t0, t1 = (WIN_W / 2, WIN_W / 2 + SLIT) if sgn > 0 else (-WIN_W / 2 - SLIT, -WIN_W / 2)
            c.append(_snap_box(nm + "_slit" + tag, ax, n, e, ct, P["d_skin"] - 0.1, P["d_out"] + 0.15, t0, t1, P["z_rab"] - 0.5, SLIT_TOP(), "cut", "Lid"))
            # round the slit end (both corners = full round of the 0.8 slit): stress relief at the tab root
            um = e + n * (P["d_skin"] + P["d_out"]) / 2
            edges = []
            for tt in (t0, t1):
                tm = ct + tt
                edges.append([r5(um), r5(tm), SLIT_TOP()] if ax == "x" else [r5(tm), r5(um), SLIT_TOP()])
            c.append({"command": "solid.fillet", "params": {"edges": edges, "radius": SLIT_FILLET, "body": "Lid", "name": nm + "_slitRound" + tag}})
    return c


def stage_tray_features():
    c = []
    zt_cone = P["tf"] + P["bump_h"]
    for i, (x, y) in enumerate(BUMPS, 1):
        c.append(cyl("FrontCone%d" % i, x, y, P["tf"] - 0.2, P["bump_d"], P["bump_h"] + 0.2, "join", "Tray"))
        c.append({"command": "solid.chamfer", "params": {"edges": [[r5(x + P["bump_d"] / 2), y, r5(zt_cone)]], "distance": P["bump_tip"], "body": "Tray", "name": "FrontCone%d_tip" % i}})
    z0 = SN_Z0()
    for nm, ax, n, e, ct in SITES:
        c.append(_snap_box(nm + "_bump", ax, n, e, ct, P["d_rab"] - 0.1, P["d_rab"] + SN_PROUD, -WIN_W / 2, WIN_W / 2, z0, z0 + SN_H, "join", "Tray"))
        u = P["d_rab"] + SN_PROUD
        pk = lambda z: [r5(e + n * u), ct, r5(z)] if ax == "x" else [ct, r5(e + n * u), r5(z)]
        # top edge: first face = the up-facing top face (radial), second = the outer face (axial)
        c.append({"command": "solid.chamfer", "params": {"edges": [pk(z0 + SN_H)], "distance": SN_TOP_R, "distance2": SN_TOP_Z, "body": "Tray", "name": nm + "_rampTop"}})
        # bottom edge: first face = the outer face (axial), second = the down-facing bottom face (radial)
        c.append({"command": "solid.chamfer", "params": {"edges": [pk(z0)], "distance": SN_BOT_Z, "distance2": SN_BOT_R, "body": "Tray", "name": nm + "_rampBot"}})
    c.append(cyl("HangTower", 35.0, P["tower_y"], 0, P["tower_d"], P["z_rim"], "join", "Tray"))
    c.append(cyl("HangHole", 35.0, P["tower_y"], -1, 3.0, P["z_rim"] + 2, "cut", "Tray"))
    for zz in (0.0, P["z_rim"]):
        c.append({"command": "solid.chamfer", "params": {"edges": [[36.5, P["tower_y"], r5(zz)]], "distance": 0.5, "body": "Tray", "name": "HangHole_ch%d" % int(zz)}})
    return c


def stage_lid_features():
    c = []
    zt, tl, zl = P["zt"], P["tl"], P["zl"]
    # 3 spring fingers: cantilever 1.2 mm thick (plate thinned from the outside), cone hangs below the plate
    for i, (xb, yb, d) in enumerate(FINGERS_B, 1):
        x, y0 = r5(xc(xb)), r5(yc(yb))
        s = -d                                    # CAD y direction of the finger
        ye = y0 + s * (FINGER_L + 1.5)            # free end
        hw = FINGER_W / 2
        c.append(box3("Finger%d_pocket" % i, x - hw, x + hw, y0 + s * 0.8, ye, zt + FINGER_T, zl + 0.1, "cut", "Lid"))
        for sg, tag in ((1, "L"), (-1, "R")):
            xa, xb2 = (x + hw, x + hw + FINGER_SLIT) if sg > 0 else (x - hw - FINGER_SLIT, x - hw)
            c.append(box3("Finger%d_slit%s" % (i, tag), xa, xb2, y0 + s * 0.8, ye + s * FINGER_SLIT, zt - 0.1, zl + 0.1, "cut", "Lid"))
        c.append(box3("Finger%d_slitEnd" % i, x - hw - FINGER_SLIT, x + hw + FINGER_SLIT, ye, ye + s * FINGER_SLIT, zt - 0.1, zl + 0.1, "cut", "Lid"))
        cx, cy = r5(x), r5(y0 + s * FINGER_L)
        tip = P["zA_out"] - P["finger_crush"]
        c.append(cyl("FingerCone%d" % i, cx, cy, tip, P["bump_d"], zt + 0.2 - tip, "join", "Lid"))
        c.append({"command": "solid.chamfer", "params": {"edges": [[r5(cx + P["bump_d"] / 2), cy, r5(tip)]], "distance": P["bump_tip"], "body": "Lid", "name": "FingerCone%d_tip" % i}})
    for i, (x, y) in enumerate(MOUNTS, 1):
        c.append(cyl("TipPocket%d" % i, x, y, zt - 0.1, P["tip_pocket_d"], P["tip_pocket_depth"] + 0.1, "cut", "Lid"))
    yb0, yb1 = 73.6, 93.4
    y0, y1 = r5(yc(yb1)), r5(yc(yb0))
    c.append(box3("SwPocket", SW1[0] - 3.5, SW1[0] + 3.5, y0, y1, zt - 0.2, P["z_pock_top"] + zt - zt, "cut", "Lid"))
    # DFM F5: radius 1.0 where the thin membrane meets the pocket end wall (hinge side, y = y1): concave edge, adds material
    c.append({"command": "solid.fillet", "params": {"edges": [[SW1[0], y1, P["z_pock_top"]]], "radius": 1.0, "body": "Lid", "name": "BtnHingeRound"}})
    zc = P["z_pock_top"] - 0.1
    sl_h = zl + 0.2 - zc
    for nm, xx in (("BtnSlitL", SW1[0] - (2.3 + SLIT / 2)), ("BtnSlitR", SW1[0] + (2.3 + SLIT / 2))):
        c.append(box3(nm, xx - SLIT / 2, xx + SLIT / 2, 13.0, 30.4, zc, zl + 0.2, "cut", "Lid"))
        c.append(cyl(nm + "_relief", xx, 30.4, zc, 1.6, sl_h, "cut", "Lid"))
    c.append(box3("BtnSlitEnd", SW1[0] - 2.3 - SLIT, SW1[0] + 2.3 + SLIT, 13.0 - SLIT, 13.0, zc, zl + 0.2, "cut", "Lid"))
    post_z0 = P["zA_out"] + P["sw1_top"] + P["sw1_post_gap"]
    c.append(cyl("BtnPost", SW1[0], SW1[1], post_z0, 2.0, P["z_pock_top"] + 0.1 - post_z0, "join", "Lid"))
    c.append(cyl("TowerClear", 35.0, P["tower_y"], P["z_rab"] - 1.0, P["tower_d"] + 0.4, zl - P["z_rab"] + 2.0, "cut", "Lid"))
    c.append(box3("PryTab", 30.0, 40.0, -P["d_out"] - 2.5, -P["d_out"] + 0.5, zt, zl, "join", "Lid"))
    return c


def stage_refs(loops):
    """Reference bodies for the fit check: boards (with holes), battery holder, spacers, screws and nuts."""
    c = []
    zB, zA = P["zB_out"], P["zA_out"]
    c += sketch_with_loops("BoardOutline", 0, [loops["board"]])
    c.append({"command": "solid.extrude", "params": {"sketch": "BoardOutline", "start_offset": zB, "distance": 1.0, "operation": "new", "body_name": "Ref_B", "name": "RefB"}})
    c.append({"command": "solid.extrude", "params": {"sketch": "BoardOutline", "start_offset": zA - 1.0, "distance": 1.0, "operation": "new", "body_name": "Ref_A", "name": "RefA"}})
    c.append({"command": "solid.box", "params": {"center": [35.0, 33.9, r5(zA - 1.0 - 5.65)], "length": 22.4, "width": 62.2, "height": 11.3, "operation": "new", "body_name": "Ref_Holder", "name": "RefHolder"}})
    for i, (x, y) in enumerate(MOUNTS, 1):
        c.append({"command": "sketch.create", "params": {"plane": "XY", "offset": zB + 1.0, "name": "Sp%d" % i}})
        c.append({"command": "sketch.circle.center", "params": {"center": [x, y], "radius": P["spacer_od"] / 2}})
        c.append({"command": "sketch.circle.center", "params": {"center": [x, y], "radius": P["spacer_id"] / 2}})
        c.append({"command": "sketch.finish", "params": {}})
        c.append({"command": "solid.extrude", "params": {"sketch": "Sp%d" % i, "distance": P["spacer_l"], "operation": "new", "body_name": "Spacer_%d" % i, "name": "Spacer%d" % i}})
    for i, (x, y) in enumerate(MOUNTS, 1):
        c.append(cyl("RefMountHole%d" % i, x, y, zB - 1.0, 2.2, 20.0, "cut", None))
        c[-1]["params"]["participants"] = ["Ref_B", "Ref_A"]
    c.append(cyl("RefHangHole", 35.0, 100.5, zB - 1.0, 1.4, 20.0, "cut", None))
    c[-1]["params"]["participants"] = ["Ref_B", "Ref_A"]
    for i, (x, y) in enumerate(MOUNTS, 1):
        c.append({"command": "solid.cylinder", "params": {"diameter": 2.0, "height": 17.3, "base": [x, y, r5(zB - 1.3)], "operation": "new", "body_name": "Fastener_%d" % i, "name": "Screw%dShank" % i}})
        c.append({"command": "solid.cylinder", "params": {"diameter": 3.8, "height": 1.3, "base": [x, y, r5(zB - 1.3)], "operation": "join", "targets": ["Fastener_%d" % i], "name": "Screw%dHead" % i}})
        c.append({"command": "solid.cylinder", "params": {"diameter": 4.6, "height": 1.2, "base": [x, y, r5(zA)], "operation": "join", "targets": ["Fastener_%d" % i], "name": "Nut%d" % i}})
    return c


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    for p, ok, txt in check_bumps():
        print("point", p, "OK" if ok else "FAIL", txt)
        assert ok
    loops = {k: (offset_filleted(P["d_cav"]) if k == "cav" else offset_sharp(P[k])) for k in ("cav", "d_rab", "d_skin", "d_out")}
    loops["board"] = offset_filleted(0.0)
    for k, s in loops.items():
        print("loop", k, "segments", len(s), "area %.1f" % area_of(s))
    json.dump(P, open(os.path.join(out, "params.json"), "w"), indent=1)
    json.dump(stage1_bodies(loops), open(os.path.join(out, "stage1_bodies.json"), "w"))
    json.dump(stage_lid_cuts(), open(os.path.join(out, "stage3_lidcuts.json"), "w"))
    json.dump(stage_tray_features(), open(os.path.join(out, "stage4_trayfeat.json"), "w"))
    json.dump(stage_lid_features(), open(os.path.join(out, "stage5_lidfeat.json"), "w"))
    json.dump(stage_refs(loops), open(os.path.join(out, "stage6_refs.json"), "w"))


if __name__ == "__main__":
    main()
