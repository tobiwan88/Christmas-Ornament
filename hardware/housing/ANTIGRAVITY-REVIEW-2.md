# Sparring round 2 for Antigravity: attack housing v2 (answered 2026-11-28; answer folded into HOUSING.md section 3; v3 is the current design)

---

Role: you are a mechanical engineer who designs 3D-printed snap-fit enclosures and a skeptical design reviewer. In round 1 you reviewed
a first version of this housing; six of your points were adopted. Below is v2. Attack it. Do not praise it, do not restate it. Find what
will fail on the first print or within 20 open/close cycles, and say how sure you are. Do not ask me questions: state assumptions.
Where you recompute one of my numbers, show the formula and your result. If one of my numbers is wrong, say which and by how much.

## Object (unchanged)
Battery-powered Christmas tree ornament: two bare 1.0 mm FR4 boards (A back, B front), 70 x 105 mm tree outline (tip up, three tiers on a
26 mm trunk, concave corners R1.0), stacked with a 12.0 mm gap, outer face to outer face 14.0 mm (+-0.4 mm stack tolerance), 16 RGB LEDs
0.65 mm worst-case height on the two OUTER faces, seen through the housing. Two M2 x 16 screws with thin nuts (nut 1.2 mm) through two
12.0 mm printed spacers. Tact switch 2.0 mm tall on board A's outer face, pressed through the housing. Chip antenna at the tip: plastic only
within 17 mm. Battery holder 62.2 x 22.4 x 11.3 mm between the boards. Hangs from a thread. Opened for batteries and flashing, at least 20 cycles.
Material not fixed: FDM clear PETG (0.4 nozzle, 0.16 layers) or tough clear SLA resin.

## Housing v2 (CAD frame: z = 0 outside of the front wall, z grows toward board A and the lid)
Two parts + 2 spacers. Tray (front wall + side walls, open at the back), lid (plate + skirt, snaps over a rabbet on the tray's outside).

- Outline: board outline + 0.30 mm clearance = cavity. Outer skin = outline + 3.5 mm (wall 3.2). Outer size 77.0 x 112.0 x 21.2 mm.
- Front wall 1.6 mm. Cavity clear height 17.0 mm (z 1.6 to 18.6). Board B outer face z 3.2, B inner 4.2, A inner 16.2, A outer 17.2.
- Board B rests on 6 rigid cones on the front wall: base dia 2.4, 1.6 tall, 45 degree tip chamfer, tip dia 0.4, no interference.
  Screw heads (1.3 mm) sit in the 1.6 mm gap in front of B, 0.3 mm clear of the wall.
- Lid plate 2.6 mm (z 18.6 to 21.2), underside 1.4 mm above board A's outer face (nut top 0.2 mm clear). Screw tips (19.2) enter
  dia 3.0 x 0.9 deep pockets in the plate.
- z preload: 3 spring fingers in the lid plate. Each is a cantilever 5.0 wide, 1.2 thick (plate thinned from the outside), root to cone 9.0 mm,
  0.6 mm slits around it. A cone (dia 2.4, 45 degree tip, tip dia 0.4) hangs from the finger and touches board A with 0.25 mm nominal deflection.
- Rabbet joint: tray wall above the cavity 1.60 mm, air gap 0.15 mm, lid skirt 1.45 mm, skirt height 8.0 mm, rabbet depth 8.0 mm, outside flush.
- 4 snap tabs in the skirt: 6 mm wide between two 0.6 mm slits that end 0.5 mm below the lid plate (free length about 5.1 mm to the hook).
  Hook = blind recess 0.35 deep (leaves 1.10 mm) in the skirt's inner face. Tray side: bump 2.0 high, 0.4 proud, 45 degree ramps 0.35 top
  and bottom. Deflection to pass the bump about 0.25 mm.
- Switch: 1.0 mm membrane over a 7 x 15.4 pocket in the lid; a U-slot (slits 0.6) frees a 4.6 mm wide cantilever, 9.8 mm from post to hinge,
  dia 1.4 relief holes at the hinge end of the slits; dia 2.0 post, tip 0.15 mm above the switch top (switch top = A outer + 2.0).
- Hang: tower dia 7.6 with a dia 3.0 hole at the tip, full height; the lid is notched around it. Tower meets the tip over about 5.9 mm.
- Pry lip 10 x 3 mm at the trunk bottom (no snap there). Print: tray front face down, lid plate down.

## My own estimates (check them)
- Snap strain 3 t d / (2 L^2) = 3 x 1.45 x 0.25 / (2 x 5.1^2) = 2.1 %. Tab stiffness E w t^3 / (4 L^3) with E 2 GPa: about 69 N/mm,
  so about 17 N lateral and about 30 N axial (45 degree ramp, friction 0.3) per snap, about 120 N if 4 engage together.
- Spring finger: about 5.9 N/mm, 1.5 N each at 0.25 mm, strain at 0.65 mm (stack +0.4) about 1.4 %.
- Walls under 1.6 mm that I accept: skirt 1.45, recess remainder 1.10, finger 1.2, membrane 1.0 (flexures).

## Attack list (answer each in 2 to 4 lines, then add anything I did not list)
1. Is the 4-snap, 45 degree design really openable by hand 20 times with one pry lip at the trunk bottom? What is the peel sequence and what breaks first?
2. Is about 120 N peak insertion force acceptable for a 77 x 112 mm lid, and what is the lowest-risk way to cut it by half?
3. FDM layer direction: the snap tabs and fingers print as vertical walls in this orientation. Which of them are loaded across layer lines? Recommend a different orientation or geometry if so.
4. Do the 0.6 mm slits and the 1.2 mm finger / 1.0 mm membrane survive a 0.4 mm nozzle at 0.16 layers, and in SLA? Give the smallest slit and thickness you trust per process.
5. The tray cones are rigid and the lid fingers push the stack onto them: any rattle, board bow or LED contact path? What happens at stack 13.6 mm and 14.4 mm?
6. The tower: is a 5.9 mm chord plus dia 7.6 enough for a hung 60 to 80 g ornament dropped from 1.5 m? What would you change (shape, fillet, rib), staying plastic-only at the tip?
7. The lid skirt is 1.45 mm and the tray rabbet wall 1.6 mm: any warp, sink or seam problem at an 8 mm tall joint around a tree outline with R1.0 concave corners?
8. Optics: 1.5 mm of air plus 1.6 mm wall in front of B's LEDs, 1.4 mm plus 2.6 mm plate behind A. Any hot-spot or visibility problem for 0.4 mm RGB LEDs, and would you texture or leave clear?
9. Spacer: a printed tube OD 4.8, ID 2.4, 12.0 mm long carries the M2 preload between the boards. Compare creep and tolerance of PETG against resin. Is it sound, or would you add a washer or keep a metal standoff?
10. Single biggest design risk, and the one change you would make before printing.

## Deliverable (max 2 pages)
A ranked list of the 5 most likely failures (cause, how sure you are, first-print test, fix with numbers), then answers 1 to 10 above,
then a go / no-go for printing v2 as is.
