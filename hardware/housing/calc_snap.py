#!/usr/bin/env python3
"""Snap tab, spring finger and button numbers of the TREE-01 housing (v4), from gen_housing.P and the Bambu PLA Translucent TDS.

Every number the HOUSING.md tables quote comes from here (rule: numbers from scripts, not from memory).
Model: Euler cantilevers, stepped thickness for the tab, tip load at the contact point; stress = M c / I at the root of each step.
Material (TDS, best case: annealed, 100 % infill): E_xy 2880, E_z 2550 MPa; tensile xy 55.4, z 28.9 MPa; derating for as-printed 0.6 (a guess,
the TDS gives no as-printed value).  Notch factor Kt = 2.0 at the slit-end round (a guess, FEA not done).

Usage: python3 calc_snap.py
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_housing as G  # noqa: E402

P = G.P
E_XY, E_Z = 2880.0, 2550.0
S_XY, S_Z = 55.4, 28.9
DERATE = 0.6
KT = 2.0
MU = 0.3


def tab_profile(s, t_thin, t_thick, s_step):
    """Thickness at distance s from the load point towards the root: thick up to s_step, thin above."""
    return t_thick if s < s_step else t_thin


def tab_response(d, L, w, t_thin, t_thick, s_step, E):
    """Tip deflection d at the load point, load point L below the root. Returns (F lateral N, stress at root MPa, stress at the step MPa)."""
    n = 4000
    ds = L / n
    comp = 0.0   # integral of s^2 / (E I) ds
    for i in range(n):
        s = (i + 0.5) * ds
        t = tab_profile(s, t_thin, t_thick, s_step)
        comp += s * s / (E * w * t ** 3 / 12.0) * ds
    F = d / comp
    s_root = 6.0 * F * L / (w * t_thin ** 2)
    s_stp = 6.0 * F * s_step / (w * t_thick ** 2) if s_step < L else 0.0
    return F, s_root, s_stp


def snap_numbers():
    e = G.SN_PROUD - P["skirt_gap"]
    w, t_thin, t_thick = G.WIN_W, G.TAB_T, P["d_out"] - P["d_skin"]
    z_root = P["zt"]    # effective root: the tab is rooted in the plate from its underside; the slit end above (19.9) only rounds the notch (conservative)
    z_step = G.POCKET_Z0()
    flat_lo = P["z_rab"] + G.SN_BOT_Z + (G.SN_Z0() - P["z_rab"])     # top of the bottom ramp (lab z)
    flat_hi = P["z_rab"] + (G.SN_Z0() - P["z_rab"]) + G.SN_H - G.SN_TOP_Z   # start of the top ramp
    rows = []
    for tag, z_c, ratio in (("close, contact at the top-ramp end", flat_hi, (math.tan(math.atan2(G.SN_TOP_R, G.SN_TOP_Z)) + MU) / (1 - MU * math.tan(math.atan2(G.SN_TOP_R, G.SN_TOP_Z)))),
                            ("open, contact at the bottom-ramp end", flat_lo, (math.tan(math.atan2(G.SN_BOT_R, G.SN_BOT_Z)) + MU) / (1 - MU * math.tan(math.atan2(G.SN_BOT_R, G.SN_BOT_Z))))):
        L = z_root - z_c
        s_step = max(0.0, z_step - z_c)
        for lab, dd in (("nominal", e), ("tol -0.1", e - 0.10), ("tol +0.1 (bump +, skirt -)", e + 0.20), ("seated preload", G.SHOULDER_PRELOAD)):
            F, sr, ss = tab_response(dd, L, w, t_thin, t_thick, s_step, E_Z)
            rows.append((tag, lab, dd, L, F, F * ratio, sr, sr * KT))
    return e, rows


def finger_numbers():
    """Spring finger: width FINGER_W, thickness FINGER_T, root (pocket start) to cone = FINGER_L - 0.8; XY properties (beam lies in the layer plane)."""
    L = G.FINGER_L - 0.8
    w, t = G.FINGER_W, G.FINGER_T
    k = E_XY * w * t ** 3 / (4 * L ** 3)
    out = []
    for lab, d in (("stack 13.6", 0.0), ("stack 14.0", P["finger_crush"]), ("stack 14.4", P["finger_crush"] * 2)):
        sig = 1.5 * E_XY * t * d / L ** 2
        out.append((lab, d, k * d, sig))
    return L, k, out


def button_numbers():
    L = 30.4 - G.SW1[1] + 0.8     # post (centre) to hinge line (pocket end)
    w, t = 4.6, P["zl"] - P["z_pock_top"]
    k = E_XY * w * t ** 3 / (4 * L ** 3)
    travel = P["sw1_post_gap"] + 0.30    # post gap + switch travel (assumed 0.30 mm; part name HX 3x4x2-2P-1.6N, no datasheet)
    F = k * travel
    sig = 1.5 * E_XY * t * travel / L ** 2
    return L, w, t, k, travel, F, sig


def button_force_limited(f_switch=1.6):
    """Upper bound for the hinge stress when the thumb does not press on the post: the switch force f_switch (part name HX 3x4x2-2P-1.6N, no datasheet)
    is then carried through the tab, M = f_switch * L, sigma = 6 M / (w t^2). A press ON the post cancels the switch reaction and loads the hinge only
    with the beam spring (button_numbers: 16.3 MPa). No notch factor (R1.0 at the hinge step helps; FEA not done)."""
    L, w, t, k, travel, F_beam, _ = button_numbers()
    return f_switch, 6.0 * f_switch * L / (w * t * t)


if __name__ == "__main__":
    e, rows = snap_numbers()
    print("skirt %.2f, tab %.2f, bump proud %.2f, gap %.2f, engagement e %.2f, shoulder preload %.2f" % (
        P["d_out"] - P["d_skin"], G.TAB_T, G.SN_PROUD, P["skirt_gap"], e, G.SHOULDER_PRELOAD))
    print("derated Z strength %.1f MPa; 25 %% of it %.1f MPa; best-case Z %.1f MPa; Kt %.1f" % (S_Z * DERATE, 0.25 * S_Z * DERATE, S_Z, KT))
    for r in rows:
        print("%-38s %-28s d %.2f L %.2f  F_lat %.2f N  F_axial %.2f N  sigma %.1f MPa  x Kt %.1f MPa" % r)
    L, k, out = finger_numbers()
    print("finger L %.1f k %.2f N/mm" % (L, k))
    for lab, d, F, sig in out:
        print("  %s deflection %.2f F %.2f N sigma_xy %.1f MPa (%.0f %% of derated XY %.1f)" % (lab, d, F, sig, 100 * sig / (S_XY * DERATE), S_XY * DERATE))
    L, w, t, k, tr, F, sig = button_numbers()
    print("button L %.1f w %.1f t %.2f k %.2f N/mm travel %.2f F %.2f N sigma %.1f MPa (x Kt1.5 %.1f)" % (L, w, t, k, tr, F, sig, 1.5 * sig))
    Ft, st = button_force_limited()
    print("button, press off the post (upper bound, switch %.1f N from the part name only): hinge sigma %.1f MPa = %.0f %% of best-case XY %.1f, %.0f %% of derated %.1f" % (
        Ft, st, 100 * st / S_XY, S_XY, 100 * st / (S_XY * DERATE), S_XY * DERATE))
    fo = finger_numbers()[2]
    print("lid lift by 3 fingers at stack 14.0 / 14.4 (pure beam, upper bound): %.2f / %.2f N; snap open force x4 nominal / tol -0.1: %.2f / %.2f N" % (
        3 * fo[1][2], 3 * fo[2][2], 4 * rows[4][5], 4 * rows[5][5]))
