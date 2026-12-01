# TREE-01 housing v4 (FINAL candidate): Bambu PLA Translucent tray + snap lid + 2 printed spacers (2026-11-28, proposal, engineer decides)

Status: v4 = v3 plus the accepted findings of the independent FDM DFM review (NO-GO on the exact v3 STLs). Built in SolidCraft, verified on the exported
meshes (numpy), NOT printed yet. Not in `CLAUDE.md`, `hardware/README.md`, `DECISIONS.md` or any `BOARD.md` yet (proposed wording at the end).
`cad/v1`, `cad/v2`, `cad/v3` are superseded: do not print them (v3 stays for the diff; its tab was 1.6 mm thick, 11 mm skirt, 0.15 mm engagement).

Decisions taken by the engineer (recorded here, not yet in DECISIONS.md): 1. Material Bambu PLA Translucent (FDM). 2. Growth to 77.5 x 112.5 x 21.7 mm accepted.
3. Spacers stay printed; B's ground (D31) goes through the metal M2 screws, not through the spacers. 4. SolidCraft is the CAD tool.

**Read first (honest summary).** Two DFM targets are NOT met and cannot be met with this tab and these constraints: (a) snap stress under 25 % of the derated Z strength
(best achievable 6.4 to 7.6 MPa nominal against 4.3 MPa; 11 to 14 MPa at the worst tolerance), (b) per-snap opening force 4 to 10 N (1.3 N nominal). The two targets
contradict each other (section 5). Both are decided by a 2-snap print coupon, not by more CAD. The button hinge is also unresolved until the switch force is read from a datasheet (section 5.3).

Files (`hardware/housing/`): `gen_housing.py` (generator; `PYTHONPATH=. python3 -B gen_housing.py OUT` writes the SolidCraft step files `stage1..6`),
`calc_snap.py` (every snap, finger and button number below), `check_stl.py` (mesh checks: manifold, volume, overhang, snap profile, thin walls),
`draw_housing.py` (drawings cut from the STL, labels measured on the mesh), `cad/tree01_housing.sc` (SolidCraft design, 9 bodies),
`cad/tree01_tray.stl|step`, `cad/tree01_lid.stl|step`, `cad/tree01_spacer.stl` (2 tubes, print standing), `cad/tree01_stack_assembly.step`
(housing + reference boards, holder, screws, spacers), `drawings/D1..D4_*.png`, `renders/v4_*.png`, `ANTIGRAVITY-BRIEF.md`, `ANTIGRAVITY-REVIEW-2.md`, `cad/v1..v3`.
Regenerate the drawings: `python3 -B draw_housing.py` (reads `cad/`). Python needs only numpy and PIL.

## 1. Concept (unchanged)

A: tray + lid (split at board A's outer face), 2 printed spacers. Considered and rejected: B clamshell (seam mid-gap, boards float), C screwed bezels (not protective).
Both Antigravity reviews and the DFM review agree with A.

## 2. Material: Bambu PLA Translucent (data sheet V3.0, supplied by the engineer)

| Property | Value | Use here |
|---|---|---|
| E XY / Z | 2880 / 2550 MPa | beam stiffness |
| Tensile XY / Z | 55.4 / 28.9 MPa (annealed, 100 % infill: best case) | Z is the limit for the snap tabs (vertical beams, bending across layers) |
| Derating for as printed | 0.6 (guess, the sheet has no value) | derated Z 17.3 MPa, derated XY 33.2 MPa |
| Notch factor at slit ends / hinge | 2.0 / 1.5 (guesses, no FEA) | shown as "x Kt" |
| Tg / HDT 0.45 | 54 / 60 degC | not for a hot car, sunny window, radiator; no annealing |
| Max overhang / bridge | 55 deg / 30 mm | no face in v4 is steeper than 55 deg from vertical (the 45 deg ramps are the steepest), see section 6 |

## 3. DFM findings: what was done (v3 to v4)

Every DFM claim was re-measured on the v3 STL or design before acting. Status: APPLIED, PARTLY, DEFERRED, DISAGREE.

| # | Finding | Status | v3 | v4 | Remark |
|---|---|---|---|---|---|
| F1 | Snap tab loaded across layers | **PARTLY** | tab 1.6, slit top z 18.6 (skirt-top), square slit end, free length to contact 9.3 mm | tab **1.2** (outer pocket 0.35 deep, 45 deg lead-in at z 7.9), slits end at **z 19.9** (0.8 above the plate underside) with **R0.38** on the slit-end edges, ledge lowered to z 4.0 (skirt 15.1) so the contact is 12.3 mm below the root | R0.8 is not possible in a 0.8 wide slit (maximum is R0.4); a larger root radius needs a keyhole relief hole. Stress target not met (section 5.1). Slit tops at 19.9 add little: the tab is rooted in the plate from z 19.1, so I take the root at 19.1 (conservative). The long beam comes from the lower ledge, not from the slit top |
| F2 | Engagement 0.15 inside the tolerance band | **APPLIED** | 0.15, bump 0.40 proud, gap 0.25 | engagement **0.25** (measured 0.25), bump **0.55** proud, gap 0.30 | worst tolerance (bump +, skirt -) 0.45, best 0.15 |
| F3 | Finger webs are unsupported ceilings | **DEFERRED** (print setting) | | | support enforcers in the 3 finger openings, first-print list. Measured: 205.5 mm2 flat ceiling at print height 1.6 |
| F4 | 0.34 play against 0.4 finger preload; F2 end flexes | **PARTLY** | shoulder 0.34 above ramp contact | shoulder 1.45 above ledge, ramp contact 1.40, seated preload **0.05 mm**; bump z moved to layer multiples (5.2 to 7.6) | The lid is drawn onto the ledge by 0.14 N lateral per snap. F2 interference NOT raised: 0.8 nominal means 1.6 at stack 14.4 = 46 MPa XY, over the strength. The limit of 25 MPa at stack 14.4 allows 0.43 nominal, and 0.40 is already there. Risk: finger lift against snap hold (section 5.4) |
| F5 | Button hinge | **PARTLY** | membrane 0.8, square step | membrane (tab) **1.0** (5 layers), **R1.0** at the hinge step | switch force unknown (section 5.3) |
| F6 | Ledge and rim at layer multiples, single seat | **APPLIED** | ledge 8.1, rim 19.1 | ledge **4.0** (20 layers), rim **19.0** (95 layers); lid seats on the ledge only; rim to lid underside air 0.1 | ledge 4.0 instead of the proposed 8.2: it is the lever of F1 (longer tab). Lid is 17.7 tall now (z 4.0 to 21.7) |
| F7 | Cone tips 0.4 flat | **APPLIED** | tip dia 0.4 | tip flat dia **0.8** (6 front cones and 3 finger pads) | finger-pad tips overlap board A by 1.407 mm3 in CAD (was 0.653): the intended 0.4 crush |
| F8 | Spacer ID | **APPLIED** | OD 4.8, ID 2.4 | OD 4.9, **ID 2.5** (wall 1.2 kept) | print 4, 5 mm brim |
| F9 | Slits 0.8 to 1.0 | DEFERRED | 0.8 | 0.8 | slit coupon on the first print |
| F10 | Skirt slivers at 6 spots | **DEFERRED (documented)** | | unchanged | not a simple cut: the slivers are inner and outer offset curves meeting at the notches; zoom check confirms they are construction artifacts, not features. Clusters up to 0.4 mm2 (check_stl); the slicer drops them. A generator change (fillet the inner offset at the 4 notches) is open |
| F11 | Rabbet gap 0.30 | **APPLIED** | 0.25 | 0.30; dependents recomputed: skirt 1.60 to 1.55, bump 0.40 to 0.55 proud, recess depth 0.25 to 0.35, bump to recess air 0.10 kept | |
| F12 | Screw-head counterbore | DEFERRED | | | head 1.3 to 1.6 vs 1.3 clearance: measure the actual screws |
| F13 | Open the cavity apex | DEFERRED | | | |
| F14 / F15 | Bed temperature, thermal note | DEFERRED (text) | | | print settings and section 7 |
| F16 | Drawing labels | **APPLIED** | | | labels measured on the mesh (`draw_housing.measure_mesh`): root to cone 12.2, finger opening 6.6, ramps 45.0 / 30.0 |

Where I disagree with the DFM report, with the measurement:
- **Ramp angles.** v3 mesh: 45.0 / 30.3 degrees from z (the report's 46.5 / 33.7 includes the 0.05 land). v4 mesh: 45.0 / 30.0.
- **Shoulder play.** 0.30 (shoulder 9.2 against ramp contact 9.5 on v3), not 0.34.
- **F2 preload.** The series model (finger, plate bow, snap rotation) gives 0.22 mm and 0.43 N per finger at nominal stack, not 0.06 mm. The preload is small but not zero.
- **F4 F2 interference 0.8.** Rejected, see the table (46 MPa XY at stack 14.4).
- **F10 as a cut.** Not a cut: see the table.
- **F1 forecast "6 MPa at 0.15, 14 at 0.35".** Mine: 4.6 MPa closing at engagement 0.15, 13.7 at 0.45. Same order, not a contradiction.

## 4. Frame and numbers (v4, measured on the STL unless stated)

CAD frame: z = 0 is the outside of the tray front wall (board B side), z grows to the back (board A, lid). `x_cad = 70 - x_board`, `y_cad = 105 - y_board`;
the view from +z is the BACK view, tip up. Outline source: `hardware/gen/tree_outline.py`.

| Item | v4 value |
|---|---|
| Outer size | 77.5 x 112.5 x 21.7 mm body (outline + 3.75 per side); tower to y 113.65, pry lip to y -6.25. Tray bbox -3.75..73.75 x -3.75..113.65 x 0..19.0 (117.4 tall with the tower); lid bbox z 4.0..21.7, y -6.25..106.79 |
| Cavity | board outline + 0.30 per side (concave R1.0 kept), front wall 1.6, clear height 17.4 (z 1.6 to 19.0 at the rim; lid underside 19.1) |
| Stack positions (unchanged) | B outer z 3.2 (on the cones), B inner 4.2, A inner 16.2, A outer 17.2, lid underside 19.1 (1.9 above A's outer face) |
| Front cones | 6, base dia 2.4, 1.6 tall, 45 deg tip chamfer, **tip flat dia 0.8**; board B rests on the tips |
| Lid fingers | 3 (F1 F3 at y 44.2 root, F2 at y 77.8), web 5.0 x **1.0 thick**, opening 6.6 wide (mesh), **root to cone 12.2** (mesh; v3 label said 13.0), slits 0.8, tip flat 0.8, cones hang to z 16.8 |
| Rabbet joint | tray wall 1.60, air gap **0.30**, lid skirt **1.55**; ledge z **4.0**, skirt 15.1 tall, rim z **19.0**; outer face flush below the tab pockets |
| Lid | plate 2.6 (z 19.1 to 21.7); pry lip 10 x 2.5 at the trunk bottom |
| Snaps | 4 tabs (trunk left and right, tier-3 underside left and right), 6.0 wide between 0.8 slits; slits z 3.5 to **19.9**; tab **1.2** thick over z 7.9 to 19.1 (outer pocket 0.35 deep, 45 deg lead-in), 1.55 below; hook recess 0.35 deep, back wall 1.20 (mesh), shoulder z 5.45 to 7.69; tray bump z **5.2 to 7.6**, **0.55 proud**, ramps 45 deg (bottom, release) and 30 deg (top, lead-in), 0.10 air between bump tip and recess back |
| Screw tips | pockets dia 3.0 x 0.9 deep in the plate (tip z 19.2); thin nut top 18.4 (0.7 clear) |
| SW1 button | tab (membrane) **1.0** over a 7 x 17.8 pocket, 4.6 wide, slits 0.8, relief dia 1.6, **R1.0 hinge round**, post dia 2.0, post gap 0.55 |
| Hang | tower dia 8.2, hole dia 3.0 with 0.5 chamfers at (35, 109.55), full tray height |
| Spacer | tube OD **4.9**, ID **2.5**, L 12.0 (z 4.2 to 16.2), 2 pcs, print standing |
| Volume and mass | tray 18.25 cm3, lid 17.47 cm3, spacers 0.167 cm3 each; at 1.24 g/cm3 (DFM value, TDS density not checked) 22.6 + 21.7 + 0.4 = about 44.7 g at 100 % infill (0.4 g less with sparse infill) |

Stack tolerance (+-0.4 around the nominal 14.0; unchanged by v4, all three clearances verified in CAD at the nominal stack):

| Stack | Nut clearance to lid | Switch post gap | Finger deflection | Finger stress (XY) |
|---|---|---|---|---|
| 13.6 | 1.10 | 0.95 | 0.00 (touches, no preload) | 0 |
| 14.0 | 0.70 | 0.55 | 0.40 (0.79 N) | 11.6 MPa, 35 % of derated |
| 14.4 | 0.30 | 0.15 | 0.80 (1.59 N) | 23.2 MPa, 70 % of derated (limit 25 MPa) |

## 5. Mechanics (beam formulas from `calc_snap.py`, material best case x derating; NOT verified by FEA or print)

### 5.1 Snap tab (Z properties)
Model: stepped cantilever (1.55 / 1.2 thick, step at z 7.9), width 6.0, root z 19.1, load at the ramp end, ramp force ratio (tan phi + mu) / (1 - mu tan phi), mu 0.3.
Contact is at the top-ramp end (closing, 12.3 mm below the root) and at the bottom-ramp end (opening, 13.5 mm).

| Case | Deflection | Closing: force / stress | Opening: force / stress | x Kt 2 (close / open) |
|---|---|---|---|---|
| Best tolerance (bump -0.1) | 0.15 | 0.57 N / 4.6 MPa | 0.76 N / 3.8 MPa | 9.1 / 7.6 |
| **Nominal** | **0.25** | **0.95 N / 7.6 MPa** | **1.26 N / 6.4 MPa** | 15.2 / 12.7 |
| Worst tolerance (bump +, skirt -) | 0.45 | 1.70 N / 13.7 MPa | 2.28 N / 11.4 MPa | 27.4 / 22.9 |
| Seated preload (shoulder) | 0.05 | 0.19 N / 1.5 MPa | 0.25 N / 1.3 MPa | 3.0 / 2.5 |

Targets against result (4 snaps, per snap):

| Target | Result | Met |
|---|---|---|
| Peak stress under 25 % of derated Z = 4.3 MPa | 6.4 to 7.6 nominal, 11.4 to 13.7 worst | **NO** (best case 3.8 to 4.6 only at the lowest tolerance) |
| Open force 4 to 10 N per snap | 1.26 nominal, 0.76 to 2.28 | **NO** |
| Close force under 8 N | 0.95 nominal, 1.70 worst | yes |

Why both cannot hold: for this tab stress per newton of opening force is 6.4 / 1.26 = 5.1 MPa/N. 4 N needs 20 MPa (above the derated 17.3); 4.3 MPa allows 0.85 N.
Only the ramp geometry changes the ratio: a steeper release ramp raises force at the same stress (55 deg from z, the overhang limit, gives 3.0 / 1.86 = 1.6 times the 45 deg force: 2.1 N nominal, 3.7 N worst, still under 4 N).
Not applied: it changes a DFM-reviewed ramp without a coupon. The strength of the retention is thus about 5 N for 4 snaps (3.0 N at the lowest tolerance): enough for a lid, not a pry-proof lock. Tolerance of the real print decides: **coupon first**.

### 5.2 Fingers (XY properties)
L 12.2, w 5.0, t 1.0: k 1.98 N/mm. Values in the stack table. Series model with the plate bow and snap rotation: 0.22 mm / 0.43 N effective preload at nominal stack.

### 5.3 Button SW1 (open item 1)
Tab L 15.0 (post to hinge), w 4.6, t 1.0 (v3: 0.8, L 14.2), k 0.98 N/mm. Travel assumed 0.85 (post gap 0.55 + 0.30 switch travel).
- Press on the post: only the beam spring at full travel, 0.83 N, 16.3 MPa (29 % of best-case XY, 49 % of derated).
- Press off the post (upper bound, switch force carried through the tab): 1.6 N x 15.0 mm gives 31.3 MPa = 57 % of best-case XY, 94 % of derated XY. R1.0 at the hinge step lowers the local peak (no FEA).
- **The 1.6 N comes from the part name (HX 3x4x2-2P-1.6N) only. The repo has no actuation force from a datasheet.** Read it before the print. If the real value is above about 2 N, widen the tab or shorten the lever.

### 5.4 Finger lift against snap hold (new in v4, needs the first print)
Three fingers push the lid off with up to 2.4 N at stack 14.0 and 4.8 N at 14.4 (pure beam, upper bound; the series model gives about 54 % of that).
The 4 snaps hold 5.1 N at nominal tolerance and 3.0 N at the lowest. So at stack 14.4 with the weakest snaps the margin is close to zero: the lid may ride up the ramp (float) instead of popping off.
Checks: close the lid on a stack built to 14.4, look for a gap at the lid edge; fallback: bump +0.05, or a 5th snap near the tip (no snap acts above y 27, an engineer decision).

## 6. Verification

| Check | Result |
|---|---|
| SolidCraft rebuild | all 5 stages OK, bodies 2, 2, 2, 2, 9 |
| `inspect.interference` | only the 3 finger-cone tips (1.407 mm3, the intended crush) and the seated snap preload (0.03 mm3); no other overlap among tray, lid, boards, holder, spacers, screws |
| Nominal stack | lid underside 19.1, nut top 18.4 (0.70 clear), post gap 0.55, finger deflection 0.40: unchanged |
| Meshes (check_stl.py) | tray, lid, spacer: 0 non-manifold edges. Volumes tray 18 247.6, lid 17 471.0, spacers 334.5 mm3 (exact 334.8) |
| Measured geometry | engagement 0.25, bump 0.55 proud, tab 1.20, skirt 1.55, tab pocket 0.35, ledge 4.0, rim 19.0, shoulder 1.45, recess back wall 1.20, ramps 45.0 / 30.0 |
| Overhang (print orientation) | no face steeper than 55 deg from vertical; 45 to 55 deg: 10.95 mm2 tray, 8.84 mm2 lid. Lid flat ceilings: 205.5 mm2 at print height 1.6 (3 finger openings: needs support), 8.4 mm2 at 16.25 (4 hook recess ceilings, 6.0 x 0.35 overhang, marginal but under a line width). Tray: 2.4 mm2 at 5.2 (the 0.1 land under each bump) |
| Thin walls | no new thin in-plane wall against v3; remaining clusters up to 0.4 mm2 are the F10 slivers and convex-corner artifacts of the test |

NOT verified: print results, forces and stresses (formulas only), snap life, brightness, the 5 deferred items below, the surface quality at the tab pocket lead-in.

## 7. Print settings (from the DFM review, kept)

| | Tray | Lid | Spacer |
|---|---|---|---|
| Orientation | front wall on bed | flip 180 deg, plate on bed | standing, pieces spaced, print 4 |
| Layer / walls | 0.20 / 4 | 0.20 / 4 | 0.20 / 3 |
| Infill | 15 % gyroid (irrelevant) | 15 % | 100 % |
| Support | none | enforcers only in the 3 finger openings, top Z gap 0.2, interface on | none |
| Seam | in the inner tree notches | in notches, never on a tab root | any |
| Cooling | 100 % after layer 3 | same | 100 %, minimum layer time 6 s |
| Brim | none (3 mm if tips lift) | none | 5 mm |
| Bed / nozzle | 55 to 60 degC textured PEI, 215 to 220 degC | same, no lower nozzle temperature on the tabs | same |

Dry the filament (50 degC, 8 h). Do not anneal (warp). Time (DFM guess): tray 1.5 to 2 h, lid 1 to 1.5 h, spacers 15 min.
Assembly: M2 x 16 screw from the front through B, spacer, A; thin M2 nut on A's outer face; drop the stack into the tray (B lands on the 6 cones); press the lid on, working around the edge (4 clicks); open: lift the pry lip and peel.

## 8. First-print checklist (all items UNVERIFIED)

1. **2-snap coupon first** (lid tab strip with hook, tray strip with bump, 6 wide): measure closing and opening force and the real engagement; 20 cycles; look for white stress marks at the slit ends. Settles section 5.1 and the bump height.
2. **Slit coupon** (0.8 and 1.0 slits, 12 mm long): do the slits stay open (F9)?
3. Finger openings with support enforcers (F3): are the webs clean? Underside quality.
4. Lid float at stack 14.4 (section 5.4) and at 13.6 (rattle).
5. Cavity width and height by caliper (expect 70.6 x 105.6 +- 0.15), the 4 concave R1.0 corners, the apex (F13), spacer ID (expect 2.2 to 2.35, M2 must pass), screw head clearance (F12).
6. SW1 click and release, 20 presses on and off the post; read the switch force.
7. Hang with a thread, pull test; light through the 1.6 mm wall; 16 LEDs free; seam positions.
8. Likely wrong on print 1: snaps too tight or too loose, slits closed, hinge crack, cone tips blunt (stack z +-0.2).

## 9. Open items

1. **SW1 force and hinge stress** (section 5.3): read the datasheet; engineer decides tab width or lever.
2. **Snap stress and force targets** (section 5.1): coupon; optional 55 deg release ramp; engineer decides.
3. **5th snap near the tip** (F4 option): engineer decision after the float check.
4. F10 sliver cut (generator change), F9 slit 1.0, F12 counterbore, F13 apex opening: deferred.
5. **GND through the spacers (D31).** Spacers are PLA; GND runs through the metal M2 screw (head on B's plated ring, nut on A's ring). Bring-up check A-GND to B-GND (ORDER.md section 5) stays; PLA creep can lower the preload.
6. Brightness through 1.6 mm frosted PLA: no data. Hot-environment limit (Tg 54 degC). Battery change = open the lid, unscrew B (hardware property, D4). USB-C opening (variant B) and TC1 opening are not cut (D37). Antenna: plastic only at the tip.
7. Tray is 117.4 mm tall because of the hang tower (this is not a 112.5 part).

## 10. Drawings and renders

Drawings (`drawings/`, slices of the STL, labels measured on the mesh where marked): D1 plan views (tray, lid), D2 sections A-A and B-B, D3 details (finger F2, button, snap S1), D4 snap S2 section with hook detail at 240 px/mm.

Renders (`renders/`, SolidCraft, translucent look = colour with opacity 0.5 on the housing; boards green, holder black, spacers white, screws metal; no text or paths in the images):
`v4_iso_front.png`, `v4_iso_back.png` (iso, closed assembly, board side and lid side), `v4_front.png`, `v4_back.png` (straight views, tip up),
`v4_lid_plate.png` (lid alone, plate toward the viewer: fingers, button, slits), `v4_lid_inside.png` (lid alone from the inside, skirt and snap windows),
`v4_tray_open_stack.png` (lid hidden, board A on top), `v4_tray_open_spacers.png` (board A hidden: spacers, holder, board B),
`v4_section_trunk.png` (section y 8.013 through the trunk and snaps S1 and S2), `v4_section_snap_S1.png` (detail of snap S1: hook, bump, recess, gap), `v4_section_long.png` (section x 35.013, tip to trunk bottom: fingers, button post, tower).
The renders show the final geometry only: tolerance and print effects are not visible. The camera views use the world frame of the design (back view = +z).

## 10a. Native drawings (SolidCraft drawing module, 2026-11-28)

A3 landscape, third angle projection (template default), one sheet per part, title block filled (rev v4, "Part drawing", created by left empty). Every dimension is a measured model dimension (no typed text). The per-part designs were rebuilt in SolidCraft from the v4 generator command lists (STEP and STL cannot be imported there), so the drawings follow the v4 model, not the STEP files. Not printed yet: all numbers are model values.

| File | Shows |
|---|---|
| `drawings/native/TREE01_tray.pdf` / `.png` | Plan from the open side with hang hole dia 3.00 and tower R4.10; section A (x=35) with front wall 1.60, ledge 4.00, clear height 17.40, depth 19.00; section B (y=7, 5:1) with trunk width 33.50, rim wall 1.60, bump height 2.40; detail C (cone, dia 2.40 / 0.80); detail D (snap S1: bump 0.55 proud, 6.00 long); notes with print orientation and snap numbers. |
| `drawings/native/TREE01_lid.pdf` / `.png` | Plan from the plate side (finger openings, SW1 U-slot, tower notch R4.30) and from the skirt side (tip pockets dia 3.00); section A (x=35) with skirt height 15.10 and hinge R1.00; section B (y=8, 4:1) through snap tabs: tab 1.20, recess 0.35; details C (finger F2: width 5.00, length 13.70, opening 6.60) and D (SW1: tab 4.60, slit 0.80, relief dia 1.60); sections E (y=85, finger thickness 1.00, plate 2.60, slit 0.80) and F (y=22: skirt 1.55, membrane 1.00); notes (as-modelled frame, printed flipped plate down, support enforcers in the 3 finger openings). |
| `drawings/native/TREE01_spacer.pdf` / `.png` | Side view (length 12.00, OD 4.90), axial section A, end view (OD 4.90, ID 2.50), print notes. |
| `cad/native/tree01_{tray,lid,spacer}_part.sc` | The SolidCraft designs with their drawings (open in SolidCraft). |

Limits of these drawings: the plan views carry no cutting-plane lines (the section and detail markers are saved with the views, only the detail frames C/D print); the overall width and height of the plans are only in the notes (the overall dimension tool refuses outlines with rounded corners); the lid sheet has no dimension for the pry lip (10 x 2.5, in the notes) or for the snap slits (0.8, from the model, shown on the finger and SW1 details); the tray sheet has no cone height (1.6). The lid ID cell is TREE01-HSG-LID, the spacer cell TREE01-SPCR (cell width limit).

## 11. Proposed wording for the engineer's docs (agents do not edit them)

- DECISIONS: "D38 | 2026-11-28 | Housing concept A v4: Bambu PLA Translucent (FDM) tray + 4-snap lid (tab 1.2, engagement 0.25) with 3 spring fingers, outside 77.5 x 112.5 x 21.7 mm accepted, 2 printed spacers OD 4.9 / ID 2.5 x 12.0 replace the brass standoffs, M2 x 16 metal screws + thin nuts carry GND (D31 reworded), snap stress and SW1 hinge stress above the DFM targets until coupon and datasheet | hardware/housing/HOUSING.md | 2-snap coupon, SW1 datasheet, bring-up GND check".
- `hardware/panel/MECHANICAL.md` section 7 item 7: "STEP of the assembled stack: hardware/housing/cad/tree01_stack_assembly.step (v4)".
- `hardware/tree-a/BOARD.md` cost table: printed housing material from the SolidCraft volumes (tray 18.25 cm3, lid 17.47 cm3, 2 spacers 0.17 cm3 each, PLA 1.24 g/cm3, slicer numbers replace these); M2 x 16 screws and thin M2 nuts replace the standoffs and the M2 x 5 screws.
