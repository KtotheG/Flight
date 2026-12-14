"""Render-only proxy of a right-angle USB-C plug and cable in the rear channel.
ASSUMED plug: body from the receptacle mouth outward ~20 mm, 12.5 mm wide (y), 7 mm thick (z);
the cable leaves the body toward the rear (+z). Cable diameter 3.6 mm. Not a print part."""
import json, math, os
import numpy as np, trimesh
import case as C

_PR = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "out", "params.json")))
TILT = _PR["hinge"]["tilt_deg"]
def _shift():
    # identical to render.py: vertex mean x/z and min y of the three case parts in the stand pose
    import os, trimesh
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
        segs.append(trimesh.creation.cylinder(radius=r, segment=[a, b], sections=24))
    for p in path:
        s = trimesh.creation.icosphere(subdivisions=2, radius=r); s.apply_translation(p); segs.append(s)
    return trimesh.util.concatenate(segs)

def _arc(c, r, a0, a1, plane, n=10):
    out = []
    for a in np.linspace(np.radians(a0), np.radians(a1), n):
        u, v = r * np.cos(a), r * np.sin(a)
        if plane == "xz": out.append((c[0] + u, c[1], c[2] + v))
        else: out.append((c[0] + u, c[1] + v, c[2]))
    return out

def _tail_world(last_dev, xg):
    a = np.radians(TILT); c, s_ = np.cos(a), np.sin(a)
    R = np.array([[1, 0, 0], [0, c, -s_], [0, s_, c]])   # device -> tilted
    shift = SHIFT
    lw = R @ last_dev + shift                              # world coords of the notch exit
    zb = lw[2]
    tw = [np.array([lw[0], 1.8, zb + 1.5]), np.array([lw[0], 1.8, zb + 7.0]),
          np.array([lw[0], 1.8, zb + 35.0]), np.array([lw[0], 1.8, zb + 75.0])]
    return np.array([(w - shift) @ R for w in tw])

def build():
    ZT = C.ZB + C.CH_RIB; ZF_ = ZT - C.CH_D
    zc = ZF_ + C.CABLE_D / 2 + 0.1
    y = C.PWR_Y; xg = C.CH_X; r = C.CABLE_D / 2
    tongue = trimesh.creation.box(extents=(7.0, 8.3, 2.6)); tongue.apply_translation((160.5, y, 1.17))
    body = trimesh.creation.box(extents=(19.0, 12.5, 7.0)); body.apply_translation((176.0, y, 1.17))
    xp = 176.0
    pts = [(xp, y, 4.6), (xp, y, zc - 4.0)]
    pts += _arc((xp - 4.0, y, zc - 4.0), 4.0, 0, 90, "xz")
    pts += [(xg + 6.0, y, zc)]
    pts += _arc((xg + 6.0, y - 6.0, zc), 6.0, 90, 180, "xy")
    pts += [(xg, C.Y0 - 3.0, zc)]
    P = np.vstack([np.array(pts), _tail_world(np.array(pts[-1]), xg)])
    cable = _tube(P, r)
    return {"plug": trimesh.util.concatenate([tongue, body]), "cable": cable}

if __name__ == "__main__":
    for k, m in build().items():
        m.export(f"out/{k}.stl"); print(k, m.bounds.round(2).tolist())
