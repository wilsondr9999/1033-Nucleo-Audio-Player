import os
import FreeCAD as App, Import, sys, re
import matplotlib; matplotlib.use("Agg")
import matplotlib.pyplot as plt
from mpl_toolkits.mplot3d.art3d import Poly3DCollection
P = os.path.dirname(os.path.abspath(__file__)) + "/"
src = P + "colored.step"
txt = open(src).read()
doc = App.newDocument("r"); Import.insert(src, "r")
COL = {"Backlight_Frame": (0.78,0.78,0.80), "TFT_Glass": (0.55,0.65,0.70), "CF_Glass": (0.55,0.65,0.70), "Polarizer": (0.12,0.12,0.13),
       "Active_Area": (0.02,0.02,0.03), "FPC": (0.85,0.50,0.10), "FPC_Stiffener": (0.08,0.08,0.08), "Contacts": (0.90,0.75,0.30)}
tris = []
for o in doc.Objects:
    if not hasattr(o, "Shape") or o.Shape.isNull() or o.TypeId != "Part::Feature": continue
    name = next((k for k in COL if o.Label.startswith(k)), None)
    if not name: continue
    print(o.Label, o.Shape.isValid(), len(o.Shape.Solids))
    v, f = o.Shape.tessellate(0.02)
    for a, b, c in f: tris.append(([tuple(v[a]), tuple(v[b]), tuple(v[c])], COL[name]))
fig = plt.figure(figsize=(14, 7))
for i, (el, az, ttl) in enumerate([(90, -90, "top"), (35, -60, "iso front"), (-35, -60, "iso back"), (0, 0, "side (from +X)")]):
    ax = fig.add_subplot(1, 4, i+1, projection="3d")
    pc = Poly3DCollection([t[0] for t in tris], facecolors=[t[1] for t in tris], edgecolors="none")
    ax.add_collection3d(pc)
    ax.set_xlim(-20, 20); ax.set_ylim(-38, 15); ax.set_zlim(-20, 20)
    ax.set_box_aspect((40, 53, 40)); ax.view_init(el, az); ax.set_title(ttl); ax.set_axis_off()
plt.tight_layout(); plt.savefig(P + "render.png", dpi=110)
print("done")
