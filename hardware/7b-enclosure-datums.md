# Waveshare 7B enclosure datums

Bench fit evidence for the 190 × 134 × 52 mm countertop concept and the
revision B rear ventilation panel. The coordinates below are reference
datums for layout. Physical fit, fabrication release and cooling
acceptance remain open.

## Manufacturer references

Waveshare publishes a DWG, dimension PDF and Creo STEP dated 2025-11-08 in
its official 7B mechanical archive. The PDF has no digital signature. The
archive SHA-256 is
`7c0fc1548cd7347c5f6c5c2727e4b83a07a5404674fc60d809638a2040b420cd`.
The PDF SHA-256 is
`fb535967bdcc4b86ac9b39293e6ac317d5149f8345a8da48ac105e724863c0f1`.
The STEP SHA-256 is
`f2104dc257ee8575459ddf74404e32faf81e4bcda23a8bfec23b6604c089986c`.
[Manufacturer resources](https://docs.waveshare.com/ESP32-P4-WIFI6-Touch-LCD-7B/Resources-And-Documents) ·
[Mechanical archive](https://files.waveshare.com/wiki/ESP32-P4-WIFI6-Touch-LCD-7B/ESP32-P4-WIFI6-Touch-LCD-7B-3D.zip)

| Feature | Nominal manufacturer dimension |
| --- | --- |
| PCB outline and thickness | 164 × 97 mm × 1.6 mm |
| Mounting centers and threads | 156 × 89 mm, four M2.5 threaded points |
| Glass outline | 164.28 ± 0.1 mm × 99.17 ± 0.1 mm |
| LCD viewing area | 154.58 ± 0.2 mm × 86.42 ± 0.2 mm |
| Viewing area offsets from glass edges, seen from front | Left 3.06, right 6.64, top 4.02, bottom 8.73 mm |
| Assembly thickness | 15.3 mm nominal |

The revision B rear panel centers the PCB with its top edge at y=18.5 and
nominal mounting centers x=17/173, y=22.5/111.5 mm. The center pattern agrees
with the manufacturer. Actual M2.5 thread depth, screw engagement,
standoff seating and washer sweep need confirmation on the delivered assembly.

The viewing area center is 1.79 mm left and 2.355 mm above the lens center.
For example, with the glass centered in a 190 × 134 mm front face, the
nominal visible-area rectangle is x=15.92 to 170.50 and y=21.435 to 107.855
mm from the top-left **front** corner. Preserve these offsets when
planning a bezel and check touch edge reach with the unit before cutting.
The glass and rear PCB do not share a single guaranteed outer perimeter.

## Side and bottom access

The following y values use the revision B **rear** view. The right-side
connections are on the opposite side when the device is viewed from the
front. Thickness is measured back from the STEP assembly's front plane.
The model bounds are for rigid parts without inserted cables.

| Right-side feature | Centerline y from rear panel top | Rigid model y range | Rigid depth from front |
| --- | ---: | ---: | ---: |
| USB TO UART Type-C | 101.90 mm | 97.13–106.71 mm | 7.89–12.05 mm |
| USB FS Type-C | 86.60 mm | 81.86–91.44 mm | 7.89–12.05 mm |
| USB OTG Type-A | 67.80 mm | 60.65–75.15 mm | 6.50–15.10 mm |
| Power switch body and actuator envelope | 33.60 mm | 28.96–38.21 mm | 8.10–10.81 mm |

The nominal 190 mm outer width puts each PCB edge 13 mm inboard. The
Type-C shells end about 13.32 mm inside the exterior right edge in the
centered layout. The vendor model's maximum rigid extent, including the
switch actuator, still leaves about 11.10 mm to that exterior edge.
A flush socket-size wall hole would leave a recessed connector. Size and
verify a recess or service opening using actual plug nose, overmold,
insertion direction and cable bend before fixing the cutout.

The board's microSD socket is unused (the product has no SD card); its assembly reference is near PCB x=83.18 mm
(panel x≈96.18 mm from the rear left edge). This STEP placement origin is
a locator for service-access planning. Verify the mouth extent, insertion
travel and finger access on the assembly, plus reachable BOOT and RESET.
Keep the bottom stand and any speaker harness clear of all service paths.
If the switch or card cannot be operated in the mockup, revise the service
opening before fabrication.
[Board port identification](https://www.waveshare.com/esp32-p4-wifi6-touch-lcd-7b.htm?sku=32510)

## Depth and airflow check

CadQuery imported the manufacturer's STEP and returned rigid assembly
bounds of 166.04 × 100.17 × 15.30 mm. Of the 52 mm nominal outer depth,
subtracting the 15.3 mm assembly and reserving the planned 15 mm rear
air gap leaves 21.7 mm for the front setback, rear wall, and any other
stack consumption. The rigid model omits real cable routing, plug
overmolds, the enclosure and fabrication tolerances.

Re-ran `python -B hardware/check_panel.py` and
`python -B hardware/thermal.py` on revision B at `5f2ca2d`. The model
uses the verified 1,276.81 mm² free area per bank and 100.31 mm centroid
separation. It retains at least 8 mm center-to-slot clearance at all four
mounts. At 40 °C ambient and 8 W assumed heat, the modeled bulk-air
temperatures are 62.03 °C open, 68.25 °C half-open and 84.44 °C blocked.
The heat-balance model has no enclosure-depth input or component
temperature output. Confirm that the actual stack, harness and stand
leave the modeled airflow path open and verify temperatures on the unit.
[Revision B evidence](https://github.com/KtotheG/Flight/pull/32#pullrequestreview-6316641307)
