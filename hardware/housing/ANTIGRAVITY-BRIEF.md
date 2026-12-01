# Brief for an independent design review (pasted into Antigravity on 2026-11-28; its answer is folded into HOUSING.md section 2)

Role: you are an industrial designer plus a mechanical engineer. Write an independent design guide for a transparent
3D-printed housing, then act as a sparring partner: attack the weak points of any concept I send you afterwards.
Do not ask me questions first; state your assumptions. This brief carries requirements only, no concept, on purpose.

## The object
A battery-powered Christmas tree ornament: two bare PCBs (1.0 mm FR4, ENIG) stacked with a 12.0 mm air gap, 70 x 105 mm
tree outline (tip up, three tiers on a 26 mm wide trunk, concave corners R1.0, convex corners sharp), 16 tiny RGB LEDs
(0.4 mm tall, +0.25 mm tolerance) on the two OUTER faces, all light is seen through the housing on both sides.

Stack, measured from the outer face of board B (front) to the outer face of board A (back): 14.0 mm, 14.8 mm with LEDs,
15.3 mm worst case.

## Fixed features (board coordinates, mm, origin top-left of the 70 x 105 box, y down, front view)
- Hanging hole D1.4 at (35, 4.5) through both boards, 4.5 mm below the tip. The tip carries a chip antenna: no metal
  within 17 mm of the tip, plastic only.
- Two M2 mounts at (10.7, 71.0) and (59.3, 71.0): M2 x 16 screw (pan head 3.8 dia x 1.3) from the front, M2 thin nut
  (4.0 AF x 1.2) on the back, through a 12.0 mm spacer between the boards. Keep-out dia 5.0 around each.
- Back face (board A outer): a tact switch 4 x 3 x 2.0 mm tall at (35, 88.8) that the user must press through the housing.
  Programming pads (flat, no part) at (52, 62): no opening wanted, the housing is opened for the first flash.
- Right trunk edge at (48, 86): optional USB-C receptacle 8.95 x 6.85 x 3.16 mm, flush with the board edge, 3.16 mm
  above board A's inner face (variant B only; the first order has no connector).
- Between the boards: a 62.2 x 22.4 x 11.3 mm battery holder (two AAA cells), cells are changed by opening the stack.

## Requirements
1. Transparent, 3D printed (SLA clear resin or FDM clear PETG: say which you assume and why).
2. Exactly two printed housing parts that snap together without tools, plus the printed spacers.
3. Tight: no rattle, boards held in x, y and z, but no force on LEDs or board edges.
4. Protective: dust, fingers, knocks from hanging on a tree, no short circuits to the PCB edge.
5. Wall >= 1.6 mm (printable), no overhang over 45 degrees in the print orientation you recommend.
6. Easy to open again (batteries, flashing) without breaking it, at least 20 cycles.
7. The ornament hangs from a thread or ribbon.

## What I want back (max 2 pages)
- 3 distinct concepts, each with: split plane, joint type, how the boards are held, how the switch is pressed, print
  orientation, 3 risks.
- Your recommendation and the 5 dimensions you would set first (with numbers and tolerances).
- A checklist for the first test print (what to measure, what will most likely be wrong).
