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

## Rear power hood (2026-12-14, CAD-only) — replaces the earlier rear cable groove
Keith's direction: "Leave the ports open just have the power routed out the back".
- The external groove, rib and bottom notch are removed, and the port-side vent bank is back at x=139.
- A compact rounded **hood** on the port side encloses the right-angle USB-C plug in the **upper** USB-C port (USB 1.1 FS direct, centre y=28.85). The hood is part of the rear shell, and its skirt reaches forward over the plug outside the front-frame wall.
  - Hood outer extent: x 166.5 to **188.3** (about 21.8 mm past the case side), y **19.5 to 38.5**, z **-5.0 to 11.5**. Walls are 2.0 mm.
  - The case body is unchanged at 169.1 × 105.0 × 21.8 mm. With the hood, the overall width is **190.9 mm**. The strain-relief lip brings the depth to 23.2 mm locally.
- Inside the hood the cable turns and exits straight out of the rear face through a **round 4.2 mm hole at (x=172.0, y=23.4)**. A raised strain-relief lip (8.0 mm diameter, 1.4 mm high) surrounds the hole. The hole is outside the case side, more than 50 mm from the kickstand recess, which ends at x=119.5. The cord then drops behind the case onto the table.
- **The ports stay open:** the lower USB-C (USB TO UART, used for flashing), USB-A and the power switch keep their original open cutouts. There is no hatch. The hood covers only the upper USB-C.
- Clearance: over the kickstand sweep from closed to open, the modelled cable and plug stay at least **42.6 mm** from the leaf. Neither the cable nor the plug intersects the rear shell.
- **Assumptions, to check against a real plug when the board arrives (Dec 26–30):**
  - Plug body 19 × 12.5 × 7 mm, measured from the case side. This is conservative; if the 19 mm is measured from the receptacle mouth, the hood can be about 2.5 mm shorter.
  - The cable leaves the plug toward the rear.
  - Cable diameter 3.6 mm.
  - The plug must be plugged in before the rear shell is fitted, because the hood is closed around it.
- `cable.py` holds the render-only plug and cable proxies, which are not printed parts.
- Renders: `renders/back-34-cable-kickstand-open.png`, `renders/back-cable-kickstand-closed.png`, `renders/side-ports-open.png`. Make them with `python render.py <dir> cable`.
