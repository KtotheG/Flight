"""Flight slim case for Waveshare ESP32-P4-WIFI6-Touch-LCD-7B (SKU 32510).

Parametric CadQuery model.  All coordinates use the Waveshare STEP frame
(ESP32-P4-WIFI6-Touch-LCD-7B_3d-20251108.stp): PCB x 0..164, y 0..97 (y=0 is
the bottom edge in landscape, the edge with the wide black glass border),
front glass face at z=-8.8, rear-most component at z=+6.5.  The USB-C, USB-A
and power switch sit on the x=164 edge (the LEFT edge seen from the front).

Run:  python case.py            -> writes out/*.step, out/*.stl, out/params.json
"""
import json, math, os
import cadquery as cq

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "out")

# ---------------------------------------------------------------- board datums
LENS = (-0.14, 164.14, -1.59, 97.59)     # cover glass x0,x1,y0,y1 (164.28 x 99.18)
LCD_FRAME_Y0 = -2.59                     # LCD frame behind the glass reaches lower
Z_GLASS = -8.8                           # front face of glass
Z_STANDOFF = 6.0                         # top of the 4 M2.5 threaded standoffs
Z_REAR_MAX = 6.5                         # tallest rear component (headers, RTC holder)
HOLES = [(4.0, 4.0), (160.0, 4.0), (4.0, 93.0), (160.0, 93.0)]   # 156 x 89

# ---------------------------------------------------------------- case params
CL = 0.4          # clearance around glass / PCB
LIP = 2.0         # bezel overlap from pocket edge (1.6 mm nominal on the glass)
T_LIP = 1.5       # bezel thickness in front of the glass
WALL = 2.0        # side wall
R_CORNER = 4.0    # plan-view corner radius
F_EDGE = 1.5      # outer edge fillet
AIR = 3.0         # rear air gap above tallest component
T_BACK = 2.0      # rear shell thickness

# kickstand
K_X0, K_X1 = 44.5, 119.5     # recess (leaf is 0.4 smaller each side)
K_T = 2.4                    # leaf thickness
K_GAP = 0.4
R_KN = 2.8                   # knuckle radius
R_CH = 3.2                   # hinge channel radius
PIN_D = 2.0                  # steel pin

# rear power hood (ASSUMPTIONS, check against a real right-angle USB-C plug)
CABLE_D = 3.6                # typical 3-4 mm USB-C cable
PWR_Y = 28.85                # upper USB-C = USB1.1 FS direct port (power)
PLUG_L, PLUG_W, PLUG_T = 19.0, 12.5, 7.0   # assumed right-angle plug body, from the receptacle mouth
PLUG_X1 = 166.54 + PLUG_L   # outer end of the plug body, measured from the case side X1 (conservative)
HOOD_WALL = 2.0
HOOD_CL = 0.8                # clearance around the plug body
HOOD_X1 = PLUG_X1 + HOOD_CL + HOOD_WALL          # 188.3
HOOD_Y0, HOOD_Y1 = 19.5, 38.5                   # between the lower USB-C and USB-A openings
HOOD_ZF = -5.0                                  # front edge of the hood skirt
EXIT_X, EXIT_Y = 172.0, 23.4                    # rear exit hole, low in the hood
EXIT_D = 4.2                                    # cable 3.6 + clearance
LIP_D, LIP_H = 8.0, 1.4                         # strain-relief lip around the hole

TILT_TARGET = 18.0           # screen tilt from vertical, degrees
TAB_T = 2.0                  # stop-tab thickness

# derived
LX0, LX1, LY0, LY1 = LENS[0] - CL, LENS[1] + CL, LENS[2] - CL, LENS[3] + CL
CX0, CX1, CY0, CY1 = LX0, LX1, LCD_FRAME_Y0 - CL, LY1        # cavity
X0, X1, Y0, Y1 = CX0 - WALL, CX1 + WALL, CY0 - WALL, CY1 + WALL
ZF = Z_GLASS - T_LIP
ZS = Z_REAR_MAX + AIR          # split plane = inner face of rear shell
ZB = ZS + T_BACK               # rear face
Z_REC = ZB - K_T - 0.2         # recess floor
YH = 70.0                      # hinge axis y
ZH = ZB - R_KN                 # hinge axis z (knuckle top flush with rear face)
Z_TROUGH = ZH - 3.1            # stop face / trough floor (z)
STOP_D = ZH - Z_TROUGH

def rbox(x0, x1, y0, y1, z0, z1, r=0.0):
    w = cq.Workplane("XY").box(x1 - x0, y1 - y0, z1 - z0, centered=False).translate((x0, y0, z0))
    if r > 0:
        w = w.edges("|Z").fillet(r)
    return w

def xcyl(x0, x1, y, z, r):
    return cq.Workplane("YZ", origin=(x0, 0, 0)).center(y, z).circle(r).extrude(x1 - x0)

# ------------------------------------------------ kickstand angle solve
def tilt_for(alpha_deg):
    a = math.radians(alpha_deg); c, s = math.cos(a), math.sin(a)
    py, pz = Y0, ZB                        # rear-bottom corner (contact)
    dy, dz = py - YH, pz - ZH              # leaf tip relative to axis
    fy, fz = YH + c * dy + s * dz, ZH - s * dy + c * dz
    return math.degrees(math.atan2(fy - py, fz - pz)), (fy, fz)

ALPHA = None
lo, hi = 5.0, 80.0
for _ in range(60):
    mid = (lo + hi) / 2
    if tilt_for(mid)[0] < TILT_TARGET: lo = mid
    else: hi = mid
ALPHA = round((lo + hi) / 2, 2)
TILT, FOOT = tilt_for(ALPHA)
# stop tab length so its lower corner touches the trough floor exactly at ALPHA
_a = math.radians(ALPHA)
TAB_L = (STOP_D - (TAB_T / 2) * math.cos(_a)) / math.sin(_a)

# knuckle segments along x (plate | leaf | plate | leaf | plate)
SEG = []
_x = K_X0
for kind, w in (("p", 12.5), ("l", 18.0), ("p", 12.4), ("l", 18.0), ("p", 12.5)):
    SEG.append((kind, _x, _x + w)); _x += w + 0.4
L_X0, L_X1 = K_X0 + K_GAP, K_X1 - K_GAP

# ------------------------------------------------ front frame
def front_frame():
    f = rbox(X0, X1, Y0, Y1, ZF, ZS, R_CORNER)
    f = f.faces("<Z").edges().fillet(F_EDGE)
    f = f.faces(">Z").edges().chamfer(0.4)
    f = f.cut(rbox(LX0, LX1, LY0, LY1, Z_GLASS, ZS + 1, 0.8))            # glass pocket
    f = f.cut(rbox(CX0, CX1, CY0, CY1, Z_GLASS + 0.5, ZS + 1, 0.8))      # body cavity
    # display window with a 0.5 mm front chamfer
    wx0, wx1, wy0, wy1 = LX0 + LIP, LX1 - LIP, LY0 + LIP, LY1 - LIP
    f = f.cut(rbox(wx0, wx1, wy0, wy1, ZF - 1, Z_GLASS + 0.01, 1.2))
    ch = (cq.Workplane("XY").workplane(offset=ZF - 0.01)
          .center((wx0 + wx1) / 2, (wy0 + wy1) / 2).rect(wx1 - wx0 + 1.0, wy1 - wy0 + 1.0)
          .workplane(offset=0.51).rect(wx1 - wx0, wy1 - wy0).loft())
    f = f.cut(ch)
    # side ports on the x+ wall (front-left edge)
    for yc in (13.585, 28.85):                                        # USB-C x2
        f = f.cut(cq.Workplane("YZ", origin=(162.0, 0, 0)).center(yc, 1.17)
                  .slot2D(12.4, 7.0).extrude(6.0))
    f = f.cut(rbox(162.0, X1 + 1, 39.85, 55.35, -2.8, 6.8, 0).edges("|X").fillet(1.5))   # USB-A
    f = f.cut(rbox(162.0, X1 + 1, 76.9, 86.9, -1.1, ZS + 1, 0).edges("|X").fillet(0.8))  # switch, open to rear
    # kickstand recess passes through the bottom wall rim
    f = f.cut(rbox(K_X0, K_X1, Y0 - 1, CY0 + 0.5, Z_REC, ZS + 1))
    return f

# ------------------------------------------------ rear shell
def rear_shell():
    p = rbox(X0, X1, Y0, Y1, ZS, ZB, R_CORNER)
    p = p.faces(">Z").edges().fillet(F_EDGE)
    p = p.faces("<Z").edges().chamfer(0.4)
    ring = (rbox(CX0 + 0.25, CX1 - 0.25, CY0 + 0.25, CY1 - 0.25, ZS - 1.5, ZS + 0.01, 0.6)
            .cut(rbox(CX0 + 2.05, CX1 - 2.05, CY0 + 2.05, CY1 - 2.05, ZS - 2, ZS + 1, 0.6)))
    p = p.union(ring)
    for (x, y) in HOLES:
        p = p.union(cq.Workplane("XY").workplane(offset=Z_STANDOFF).center(x, y).circle(3.0).extrude(ZS - Z_STANDOFF + 0.01))
    # inner bulge under the kickstand recess + hinge block with pin ribs
    p = p.union(rbox(K_X0 - 1.6, K_X1 + 1.6, CY0 + 2.1, YH + 6.0, Z_REC - 1.6, ZS + 0.01, 1.0))
    p = p.union(rbox(K_X0 - 7.5, K_X1 + 7.5, YH - 3.5, YH + 6.0, Z_TROUGH - 1.4, ZS + 0.01, 1.0))
    # recess for the leaf (open at the bottom edge)
    p = p.cut(rbox(K_X0, K_X1, Y0 - 1, YH, Z_REC, ZB + 1))
    # hinge channel
    p = p.cut(xcyl(K_X0, K_X1, YH, ZH, R_CH))
    # stop-tab sweep in the leaf segments (keeps a 1.5 mm skin on the rear face)
    a1 = math.radians(16); a2 = -math.radians(ALPHA + 16)
    pts = [(YH, ZH)] + [(YH + 4.6 * math.cos(a1 + (a2 - a1) * i / 24), ZH + 4.6 * math.sin(a1 + (a2 - a1) * i / 24)) for i in range(25)]
    for kind, sx0, sx1 in SEG:
        if kind != "l": continue
        sec = cq.Workplane("YZ", origin=(sx0 - 0.4, 0, 0)).polyline(pts).close().extrude(sx1 - sx0 + 0.8)
        sec = sec.intersect(rbox(sx0 - 1, sx1 + 1, YH - 10, YH + 10, Z_TROUGH, ZB - 1.5))
        p = p.cut(sec)
    # plate knuckles re-added in the plate segments
    for kind, sx0, sx1 in SEG:
        if kind != "p": continue
        p = p.union(xcyl(sx0, sx1, YH, ZH, R_KN))
        p = p.union(rbox(sx0, sx1, YH - 1.5, YH + 1.5, Z_TROUGH - 0.5, ZH))
    # pin bore: blind at x=K_X0-3, open into the cavity at x=K_X1+7.5
    p = p.cut(xcyl(K_X0 - 3.0, K_X1 + 8.0, YH, ZH, (PIN_D - 0.05) / 2))
    # detent dimples
    zc = Z_REC + 0.2 + K_T / 2
    for xc in (L_X0 + 0.3 - 0.3 - 0.4, L_X1 - 0.3 + 0.3 + 0.4):
        d = -1 if xc < 80 else 1
        p = p.cut(xcyl(xc - 1.1 if d < 0 else xc, xc if d < 0 else xc + 1.1, Y0 + 10.0, zc, 1.0))
    # screws: M2.5 clearance + counterbore for low-head screws
    for (x, y) in HOLES:
        p = p.cut(cq.Workplane("XY").workplane(offset=Z_STANDOFF - 1).center(x, y).circle(1.4).extrude(10))
        p = p.cut(cq.Workplane("XY").workplane(offset=ZB - 1.6).center(x, y).circle(2.7).extrude(3))
    # rear vents: two banks of 12 slots
    for xc in (25.0, 139.0):
        for i in range(12):
            yc = 14.0 + 6.0 * i
            p = p.cut(cq.Workplane("XY").workplane(offset=ZS - 2).center(xc, yc).slot2D(22.0, 3.0).extrude(10))
    # debossed radar mark + wordmark (0.4 mm)
    mx, my = 64.0, 85.5
    mark = None
    for r in (2.6, 5.6, 8.6):
        ring_ = (cq.Workplane("XY").workplane(offset=ZB - 0.4).center(mx, my).circle(r + 0.35).circle(r - 0.35).extrude(1))
        mark = ring_ if mark is None else mark.union(ring_)
    sweep = cq.Workplane("XY").workplane(offset=ZB - 0.4).center(mx, my).polyline([(0, 0), (8.6 * math.cos(math.radians(40)), 8.6 * math.sin(math.radians(40))), (8.6 * math.cos(math.radians(62)), 8.6 * math.sin(math.radians(62)))]).close().extrude(1)
    mark = mark.union(sweep)
    mark = mark.union(cq.Workplane("XY").workplane(offset=ZB - 0.4).center(mx + 4.0, my - 3.2).circle(0.8).extrude(1))
    p = p.cut(mark)
    txt = (cq.Workplane("XY").workplane(offset=ZB - 0.4)
           .center(96.0, my).text("FLIGHT", 6.5, 1.0, kind="bold", halign="center", valign="center"))
    p = p.cut(txt)   # +Z workplane: reads correctly when viewed from the rear (verified in render)
    p = power_hood(p)
    return p

def power_hood(p):
    """Compact rounded hood on the port side enclosing the right-angle power plug.
    Part of the rear shell: a skirt reaches forward over the plug outside the front-frame wall.
    The cable leaves the plug toward the rear and exits through a round hole in the hood's rear face."""
    hood = rbox(X1 - 0.01, HOOD_X1, HOOD_Y0, HOOD_Y1, HOOD_ZF, ZB, 4.0)
    hood = hood.edges(">Z").fillet(1.5)
    hood = hood.edges("<Z").fillet(1.5)
    try:
        hood = hood.edges(">X").fillet(3.0)
    except Exception as e:
        print("hood fillet skipped", e)
    p = p.union(hood)
    # hollow: open toward the port (-x) and toward the front is closed by the skirt; cavity starts at the case side wall
    cav = rbox(X1 - 0.6, HOOD_X1 - HOOD_WALL, HOOD_Y0 + HOOD_WALL, HOOD_Y1 - HOOD_WALL, HOOD_ZF + HOOD_WALL, ZS, 2.0)
    p = p.cut(cav)
    # strain-relief lip and exit hole
    lip = cq.Workplane("XY").workplane(offset=ZB - 0.01).center(EXIT_X, EXIT_Y).circle(LIP_D / 2).extrude(LIP_H + 0.01)
    lip = lip.edges(">Z").fillet(0.5)
    p = p.union(lip)
    p = p.cut(cq.Workplane("XY").workplane(offset=ZS - 1).center(EXIT_X, EXIT_Y).circle(EXIT_D / 2).extrude(10))
    try:
        p = p.edges(">Z").fillet(0.3)
    except Exception:
        pass
    return p

# ------------------------------------------------ kickstand leaf
def kickstand():
    z0, z1 = Z_REC + 0.2, ZB
    leaf = rbox(L_X0, L_X1, Y0, YH, z0, z1, 0)
    leaf = leaf.edges("|Z and <Y").fillet(1.5)
    leaf = leaf.faces(">Z").edges("not |X or <Y").fillet(0.6) if False else leaf
    # clear the plate knuckles
    for kind, sx0, sx1 in SEG:
        if kind == "p":
            leaf = leaf.cut(xcyl(sx0 - 0.4, sx1 + 0.4, YH, ZH, R_CH))
    leaf = leaf.cut(rbox(L_X0 - 1, L_X1 + 1, YH, YH + 10, z0 - 1, z1 + 1))
    for kind, sx0, sx1 in SEG:
        if kind != "l": continue
        leaf = leaf.union(xcyl(sx0, sx1, YH, ZH, R_KN))
        leaf = leaf.union(rbox(sx0, sx1, YH, YH + TAB_L, ZH - TAB_T / 2, ZH + TAB_T / 2))
    leaf = leaf.cut(xcyl(L_X0 - 1, L_X1 + 1, YH, ZH, (PIN_D + 0.25) / 2))
    # fingernail chamfer at the tip and detent bumps on the sides
    leaf = leaf.cut(cq.Workplane("YZ", origin=(L_X0 - 1, 0, 0)).polyline([(Y0 - 0.01, z1 - 1.0), (Y0 + 1.6, z1 + 0.01), (Y0 - 0.01, z1 + 0.01)]).close().extrude(L_X1 - L_X0 + 2))
    zc = z0 + K_T / 2
    for side in (-1, 1):
        xe = L_X0 if side < 0 else L_X1
        bump = xcyl(xe - 0.6, xe, Y0 + 10.0, zc, 0.8) if side < 0 else xcyl(xe, xe + 0.6, Y0 + 10.0, zc, 0.8)
        bump = bump.faces("<X" if side < 0 else ">X").edges().chamfer(0.3)
        leaf = leaf.union(bump.union(xcyl(xe - 0.5, xe + 0.5, Y0 + 10.0, zc, 0.8)))
    return leaf

def params():
    return dict(
        outer_mm=[round(X1 - X0, 2), round(Y1 - Y0, 2), round(ZB - ZF, 2)],
        bezel_visible_mm=round(WALL + CL + LIP, 2), lip_overlap_on_glass_mm=round(LIP - CL, 2),
        lip_thickness_mm=T_LIP, wall_mm=WALL, clearance_mm=CL,
        window_mm=[round(LX1 - LX0 - 2 * LIP, 2), round(LY1 - LY0 - 2 * LIP, 2)],
        z=dict(front=ZF, glass=Z_GLASS, split=ZS, rear=ZB, recess_floor=Z_REC, hinge=ZH, trough=Z_TROUGH),
        bounds=dict(X0=X0, X1=X1, Y0=Y0, Y1=Y1),
        hinge=dict(y=YH, z=ZH, knuckle_r=R_KN, channel_r=R_CH, pin_d=PIN_D, pin_len_mm=85,
                   open_angle_deg=ALPHA, tilt_deg=round(TILT, 2), tab_len=round(TAB_L, 2), foot=[round(FOOT[0], 2), round(FOOT[1], 2)]),
        kickstand=dict(x=[L_X0, L_X1], width=round(L_X1 - L_X0, 2), length=round(YH - Y0, 2), thickness=K_T),
        segments=SEG,
        power_hood=dict(outer_x=[round(X1, 2), round(HOOD_X1, 2)], y=[HOOD_Y0, HOOD_Y1], z_front=HOOD_ZF,
                        exit_hole=dict(x=EXIT_X, y=EXIT_Y, d=EXIT_D, lip_d=LIP_D, lip_h=LIP_H),
                        assumed_plug_mm=[PLUG_L, PLUG_W, PLUG_T], assumed_cable_d=CABLE_D),
    )

if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    parts = {"front_frame": front_frame(), "rear_shell": rear_shell(), "kickstand": kickstand()}
    for n, w in parts.items():
        pass
        cq.exporters.export(w, os.path.join(OUT, n + ".stl"), tolerance=0.03, angularTolerance=0.15)
        s = w.val(); print(n, "valid", s.isValid(), "vol_cm3", round(s.Volume() / 1000, 2), "bbox", [round(v, 2) for v in (s.BoundingBox().xlen, s.BoundingBox().ylen, s.BoundingBox().zlen)])
    json.dump(params(), open(os.path.join(OUT, "params.json"), "w"), indent=1)
    print(json.dumps(params(), indent=1))
