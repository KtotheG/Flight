"""Check rear panel concept in millimetres. No machining approval."""
from itertools import combinations
from math import hypot, pi, isclose
from thermal import BANK_AREA, SEPARATION
from pathlib import Path
import re
import sys
from xml.etree import ElementTree as ET

def check(path):
    if not __debug__:
        raise RuntimeError("Run with assertions enabled")
    root = ET.parse(path).getroot()
    assert root.get("viewBox") == "0 0 190 134"
    assert (root.get("width"), root.get("height")) == ("190mm", "134mm")
    cuts, guides = root.findall("{*}g")
    board = guides.find("{*}rect")
    x, y, w, h = (float(board.get(k)) for k in ("x", "y", "width", "height"))
    assert (w,h) == (164,97)
    mx, my, dx, dy, end = map(float, re.findall(r"[0-9.]+", guides.find("{*}path").get("d")))
    assert (dx,dy,end) == (156,89,mx)
    assert (mx,my) == (x+(w-dx)/2, y+(h-dy)/2)
    posts = [(i,j) for i in (mx,mx+dx) for j in (my,my+dy)]
    slots = []
    banks = [[], []]
    for rect in cuts.findall("{*}rect")[1:]:
        x,y,w,h,r = (float(rect.get(k)) for k in ("x","y","width","height","rx"))
        assert h == 2*r and w > h
        assert min(x,y,190-x-w,134-y-h) >= 5
        slots.append((x,y,x+w,y+h))
        banks[int(y>67)].append((w*h-(4-pi)*r*r, y+r))
    for a,b in combinations(slots,2):
        assert max(a[0]-b[2],b[0]-a[2],a[1]-b[3],b[1]-a[3]) >= 4
    # Bounding rectangles conservatively include the entire rounded end.
    distances = [min(hypot(max(l-i,0,i-r),max(t-j,0,j-b)) for l,t,r,b in slots)
                 for i,j in posts]
    print("Minimum clearance per mounting center (mm)", distances)
    assert min(distances) >= 6, "Mounting keep-out intersects vent"
    circles = {(float(c.get("cx")), float(c.get("cy")), float(c.get("r")))
               for c in guides.findall("{*}circle")}
    assert circles == {(i, j, 6) for i, j in posts}
    centers = []
    for bank in banks:
        area = sum(a for a,_ in bank)
        assert len(bank)==8 and 1250 <= area <= 1320
        assert isclose(area, BANK_AREA * 1e6), "Vent area differs from thermal model"
        centers.append(sum(a*y for a,y in bank)/area)
        print(f"Bank area {area:.2f} mm²")
    separation = centers[1]-centers[0]
    assert 99 <= separation <= 101
    assert isclose(separation, SEPARATION * 1000), "Stack height differs from thermal model"
    print(f"Centroid separation {separation:.2f} mm")

if __name__ == "__main__":
    check(Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).with_name("rear-vents-review.svg"))
