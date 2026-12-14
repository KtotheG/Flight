# Flight slim case for the Waveshare ESP32-P4-WIFI6-Touch-LCD-7B (part 32510)

Two-part slim enclosure: a front frame with a thin bezel, plus a rear shell with a folding kickstand. Parametric CadQuery source: `case.py`.

> **Fit is UNVERIFIED.** All geometry comes from Waveshare's `7b.stp` (sha256 f2104dc2…986c) and `7b_dim.pdf`.
> No physical board has been measured yet. The 7B arrives Dec 26–30, 2026. Check it before ordering a final print.

## Key dimensions (from `params.json`)
- Outside size: **169.1 × 105.0 × 21.8 mm**. Walls 2.0 mm, outer edges filleted (1.5 mm front fillet, 4 mm corner radius).
- Thin bezel:
  - The lip is 1.5 mm thick and overlaps the glass by **1.6 mm**.
  - The visible frame is about **4.4 mm**; the window is 161.1 × 96.0 mm.
  - Clearance to the board/glass is 0.4 mm.
- Edge cutouts:
  - Front frame: 2× USB-C, USB-A and a slot for the power switch, all on the board's port edge.
  - Rear shell: two vent banks (12 × 22×3 mm slots each).
- Assembly: the board is clamped between the bezel lip and the rear-shell bosses by **4× M2.5 screws** that go through the rear shell into the board's own threaded standoffs at 156 × 89 mm.
- Kickstand:
  - Leaf 74.2 × 75 × 2.4 mm. It folds flush into a recess in the rear shell.
  - Hinge axis at y=70, z=8.7, on a **2 mm steel pin about 85 mm long**, press-fit in the shell knuckles.
  - Stop tabs hit the trough floor at a 31.7° open angle, which gives an **18° screen tilt** in landscape.
  - Side bumps (0.6 mm) snap into wall dimples to hold it closed.

## Files
| File | What it is |
|---|---|
| `case.py` | CadQuery 2.8 model (`python case.py` writes `out/*.stl` + `params.json`) |
| `out/front_frame.stl`, `out/rear_shell.stl`, `out/kickstand.stl` | Print files (mm) |
| `render.py` | POV-Ray renders made from the STLs |
| `renders/*.png` | Front 3/4, back with kickstand open, side profile |

## Print settings
- **Preferred: SLA, Standard Resin, black or grey.** Smoothest surface and the cheapest Craftcloud quote.
  - Orient the front frame face-up (window toward the build plate is NOT recommended) so support marks land on the inside rear rim.
  - Put supports only on interior or rear faces, never on the bezel face or the outer sides.
- **Alternative: MJF PA12, dyed black.** Tougher and needs no supports.
  - Choose *Vapor Smoothed* if you want a smooth, glossy-ish finish. Standard MJF is slightly grainy.
- Use 100% infill or solid for SLA/MJF (both are solid processes anyway).
- FDM (PLA/PETG) is possible and cheap, but it leaves visible layer lines. That goes against the "smooth plastic" goal.

## Hardware (buy separately)
- 4× M2.5 low-head screws, about 8 mm long. **Check the length against the real standoff thread depth before ordering.**
- 1× 2 mm steel dowel or pin, about 85 mm (or cut from 2 mm rod).

## Known limits and unverified items
- Physical fit, port alignment, standoff thread depth and screw length are all unverified (host CAD only).
- Thermal: the rear air gap is only 3 mm, which is slimmer than the 15 mm concept in `hardware/README.md`. Thermal scripts were not run for this variant.
- No speaker opening. The board-to-case interference and kickstand sweep checks were not completed.
- Slicer and vendor support behaviour is unchecked.

## Licence
Designed for Keith Goldstein's own personal use. © 2026 KtotheG. All rights reserved for redistribution or sale; you may print copies for personal use. The board geometry is derived from Waveshare's published mechanical files.
