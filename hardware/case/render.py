"""POV-Ray renders of the Flight slim case (STL meshes + simple board proxy)."""
import json, math, os, subprocess, sys
import numpy as np, trimesh

H = os.path.dirname(os.path.abspath(__file__)); OUT = os.path.join(H, "out")
P = json.load(open(os.path.join(OUT, "params.json")))
SHOTS = sys.argv[1] if len(sys.argv) > 1 else "/workspace/flight-shots/case-design"
SCREEN = "/workspace/flight-shots/selected/06-photo-twilight-night.png"
os.makedirs(SHOTS, exist_ok=True)
YH, ZH, ALPHA, TILT = P["hinge"]["y"], P["hinge"]["z"], P["hinge"]["open_angle_deg"], P["hinge"]["tilt_deg"]

def rotx(deg, o=(0, 0, 0)):
    a = math.radians(deg); c, s = math.cos(a), math.sin(a)
    R = np.array([[1, 0, 0], [0, c, -s], [0, s, c]]); o = np.array(o, float)
    return lambda v: (v - o) @ R.T + o

def mesh2(name, v, f, mat):
    vs = ",".join("<%.3f,%.3f,%.3f>" % tuple(x) for x in v)
    fs = ",".join("<%d,%d,%d>" % tuple(x) for x in f)
    return "#declare %s = mesh2 { vertex_vectors { %d, %s } face_indices { %d, %s } %s }\n" % (name, len(v), vs, len(f), fs, mat)

def load(n):
    m = trimesh.load(os.path.join(OUT, n + ".stl")); m.merge_vertices()
    return np.array(m.vertices), np.array(m.faces)

def scene(kick_open, pose, cam, look, fname, angle=32, w=2000, h=1250, explode=0.0, cable=False):
    parts = {n: load(n) for n in ("front_frame", "rear_shell", "kickstand")}
    if cable:
        import cable as CB
        for k, m in CB.build().items():
            m.merge_vertices(); parts[k] = (np.array(m.vertices), np.array(m.faces))
    v_leaf, f_leaf = parts["kickstand"]
    if kick_open:
        v_leaf = rotx(-ALPHA, (0, YH, ZH))(v_leaf)
    parts["kickstand"] = (v_leaf, f_leaf)
    T = (lambda v: rotx(TILT)(v)) if pose == "stand" else (lambda v: v)
    allv = np.vstack([T(parts[n][0]) for n in parts])
    shift = np.array([-allv[:, 0].mean(), -allv[:, 1].min(), -allv[:, 2].mean()])
    def W(v):  # device -> world, then mirror x for POV's left-handed frame
        u = T(v) + shift; u[:, 0] *= -1; return u
    # matrix for the board proxy (same transform)
    A = rotx(TILT)(np.eye(3)) if pose == "stand" else np.eye(3)
    A = A.T  # columns are images of basis vectors
    M = np.diag([-1, 1, 1]) @ A; t = np.diag([-1, 1, 1]) @ shift
    mat = "matrix <%s>" % ",".join("%.6f" % x for x in [M[0, 0], M[1, 0], M[2, 0], M[0, 1], M[1, 1], M[2, 1], M[0, 2], M[1, 2], M[2, 2], t[0], t[1], t[2]])
    case_mat = "texture { pigment { rgb <0.045,0.047,0.05> } normal { granite 0.04 scale 0.4 } finish { ambient 0 diffuse 0.75 specular 0.35 roughness 0.02 reflection { 0.02 } } }"
    s = ['#version 3.7;', 'global_settings { assumed_gamma 1.0 radiosity { count 120 recursion_limit 2 error_bound 0.6 } }',
         'background { rgb <0.93,0.94,0.96> }',
         'camera { location <%.1f,%.1f,%.1f> look_at <%.1f,%.1f,%.1f> angle %d right x*%f }' % (*cam, *look, angle, w / h),
         'light_source { <-400,700,-500> rgb 0.9 area_light <200,0,0>,<0,0,200>,6,6 adaptive 1 jitter }',
         'light_source { <500,400,600> rgb 0.55 area_light <200,0,0>,<0,0,200>,5,5 adaptive 1 jitter }',
         'plane { y, 0 pigment { rgb <0.9,0.9,0.92> } finish { ambient 0 diffuse 0.8 reflection 0.03 } }']
    off = {"front_frame": -explode, "rear_shell": explode, "kickstand": explode * 1.8}
    extra = {"plug": "texture { pigment { rgb <0.12,0.12,0.13> } finish { diffuse 0.7 specular 0.3 } }",
             "cable": "texture { pigment { rgb <0.95,0.42,0.05> } finish { diffuse 0.75 specular 0.25 } }"}
    for n, (v, f) in parts.items():
        vv = v.copy(); vv[:, 2] += off.get(n, 0.0)
        s.append(mesh2(n.upper(), W(vv), f, extra.get(n, case_mat))); s.append("object { %s }" % n.upper())
    va = (6.5, 161.08, 7.14, 93.56)
    s.append('''box { <-0.14,-1.59,-8.8> <164.14,97.59,-1.6>
      texture { pigment { rgb 0.01 } finish { ambient 0 specular 0.9 roughness 0.002 reflection 0.06 } } %s }''' % mat)
    s.append('''box { <%f,%f,-8.82> <%f,%f,-8.81>
      texture { pigment { image_map { png "%s" map_type 0 once interpolate 2 } scale <%f,%f,1> translate <%f,%f,0> }
                finish { ambient 0 emission 0.95 diffuse 0 specular 0.9 roughness 0.002 reflection 0.05 } } %s }''' % (va[0], va[2], va[1], va[3], SCREEN, -(va[1] - va[0]), va[3] - va[2], va[1], va[2], mat))
    pov = os.path.join(OUT, fname + ".pov"); open(pov, "w").write("\n".join(s))
    png = os.path.join(SHOTS, fname + ".png")
    subprocess.run(["povray", "+I" + pov, "+O" + png, "+W%d" % w, "+H%d" % h, "+A0.2", "+Q9", "-D", "+WT8"], check=True, capture_output=True)
    print("wrote", png)

if __name__ == "__main__":
    # world: device centred at x=z=0, standing on y=0; screen faces -z, POV x mirrored
    scene(True, "stand", (-170, 120, -260), (0, 48, 0), "front-34")
    scene(True, "stand", (210, 120, 230), (0, 45, 10), "back-34-kickstand-open")
    scene(True, "stand", (420, 60, 0), (0, 45, 0), "side-profile-tilt", angle=22)
    if len(sys.argv) > 2 and sys.argv[2] == "cable":
        scene(True, "stand", (230, 130, 230), (0, 42, 10), "back-34-cable-kickstand-open", cable=True)
        scene(False, "stand", (40, 90, 330), (0, 45, 10), "back-cable-kickstand-closed", angle=30, cable=True)
        scene(True, "stand", (-300, 25, 170), (60, 8, 5), "bottom-cable-kickstand-open", angle=24, cable=True)
        scene(True, "stand", (-420, 40, 60), (-5, 40, 0), "side-ports-open", angle=24, cable=True)
