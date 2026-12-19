"""Render-only proxy of the right-angle USB-C power plug inside the rear hood, and its cable.
ASSUMED plug: body 19 mm long from the case side, 12.5 mm wide (y), 7 mm thick (z);
the cable leaves the plug body toward the rear (+z). Cable diameter 3.6 mm. Not a print part."""
import json, math, os
import numpy as np, trimesh
import case as C

_PR = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "out", "params.json")))
TILT = _PR["hinge"]["tilt_deg"]

def _shift():
    a = np.radians(TILT); c, s_ = math.cos(a), math.sin(a)
    R = np.array([[1, 0, 0], [0, c, -s_], [0, s_, c]])
    here = os.path.dirname(os.path.abspath(__file__))
    allv = np.vstack([np.array(trimesh.load(os.path.join(here, "out", n + ".stl")).vertices) @ R.T
                      for n in ("front_frame", "rear_shell", "kickstand")])
    return np.array([-allv[:, 0].mean(), -allv[:, 1].min(), -allv[:, 2].mean()])

SHIFT = _shift()

def _tube(path, r):
    path = np.asarray(path, float)
    segs = []
    for a, b in zip(path[:-1], path[1:]):
        if np.linalg.norm(b - a) > 1e-6:
            segs.append(trimesh.creation.cylinder(radius=r, segment=[a, b], sections=24))
    for p in path:
        s = trimesh.creation.icosphere(subdivisions=2, radius=r); s.apply_translation(p); segs.append(s)
    return trimesh.util.concatenate(segs)

def _bez(p0, p1, p2, p3, n=14):
    t = np.linspace(0, 1, n)[:, None]
    p0, p1, p2, p3 = [np.asarray(p, float) for p in (p0, p1, p2, p3)]
    return list((1 - t) ** 3 * p0 + 3 * (1 - t) ** 2 * t * p1 + 3 * (1 - t) * t ** 2 * p2 + t ** 3 * p3)

def build():
    y = C.PWR_Y; r = C.CABLE_D / 2
    tongue = trimesh.creation.box(extents=(7.0, 8.3, 2.6)); tongue.apply_translation((160.5, y, 1.17))
    body = trimesh.creation.box(extents=(C.PLUG_L, C.PLUG_W, C.PLUG_T)); body.apply_translation((C.X1 + C.PLUG_L / 2, y, 1.17))
    ztop = ZB_LIP = C.ZB + C.LIP_H
    # cable leaves the rear face of the plug body, bends down inside the hood to the exit hole, goes straight out
    pts = [(176.0, y, 4.6), (176.0, y, 6.6)]
    # S-bend in the x-y plane at constant z, inside the hood cavity (rear inner face z=9.5)
    zc = 7.0
    pts += [(176.0, y, zc)]
    pts += _bez((176.0, y, zc), (176.0, y - 3.0, zc), (C.EXIT_X, C.EXIT_Y + 3.0, zc), (C.EXIT_X, C.EXIT_Y, zc))
    pts += [(C.EXIT_X, C.EXIT_Y, ztop + 7.0)]
    # then curves down behind the case and lies on the table, running straight back
    a = np.radians(TILT); c, s_ = np.cos(a), np.sin(a)
    R = np.array([[1, 0, 0], [0, c, -s_], [0, s_, c]])
    last = np.array(pts[-1]); lw = R @ last + SHIFT
    xw, zw = lw[0], lw[2]
    tw = [np.array([xw, 1.8 + 4.0, zw + 5.0]), np.array([xw, 1.8, zw + 12.0]), np.array([xw, 1.8, zw + 40.0]), np.array([xw, 1.8, zw + 80.0])]
    pts += [tuple((w - SHIFT) @ R) for w in tw]
    return {"plug": trimesh.util.concatenate([tongue, body]), "cable": _tube(pts, r)}

if __name__ == "__main__":
    for k, m in build().items():
        m.export(f"out/{k}.stl"); print(k, m.bounds.round(2).tolist())
