# ER-TFT0.96-4 3D model. Units mm. Origin: centre of the 13.50 x 27.95 backlight outline,
# bottom face at Z=0, display face +Z, FPC toward -Y (unfolded), pin 1 at -X.
import os
import FreeCAD as App, Part, Import
from FreeCAD import Vector as V
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "raw.step")   # uncoloured; next step: colorize.py
d = App.newDocument("ER_TFT096_4")
W, H = 13.50, 27.95                 # backlight outline (BL)
top, bot = H/2, -H/2
def box(x0, x1, y0, y1, z0, z1):
    return Part.makeBox(x1-x0, y1-y0, z1-z0, V(x0, y0, z0))
def poly(pts, z0, z1):
    w = Part.makePolygon([V(x, y, z0) for x, y in pts] + [V(pts[0][0], pts[0][1], z0)])
    return Part.Face(w).extrude(V(0, 0, z1-z0))
parts = {}
# stack (total 1.50): backlight/frame 0.75, TFT glass 0.30, CF glass 0.25, polarizer 0.20
parts["Backlight_Frame"] = box(-W/2, W/2, bot, top, 0, 0.75)
parts["TFT_Glass"] = box(-W/2+0.1, W/2-0.1, bot+0.1, top-0.1, 0.75, 1.05)
cf_bot = top - 24.60
parts["CF_Glass"] = box(-W/2+0.1, W/2-0.1, cf_bot, top-0.1, 1.05, 1.30)
aa_top = top - 1.70; aa_bot = aa_top - 21.70; aa_c = (aa_top + aa_bot)/2
pol = box(-6.40, 6.40, aa_c-23.70/2, aa_c+23.70/2, 1.30, 1.50)
aa = box(-5.40, 5.40, aa_bot, aa_top, 1.30, 1.50)
parts["Polarizer"] = pol.cut(aa)
parts["Active_Area"] = aa
# FPC: bonded on the TFT-glass ledge, down the glass edge, then flat at the bottom level
e = bot
def y(dist): return e - dist
fpc_pts = [(-3.8, e), (3.8, e), (3.8, y(4.0)), (4.2, y(4.0)), (4.2, y(10.4)), (2.25, y(16.1)),
           (2.25, y(23.0)), (-2.25, y(23.0)), (-2.25, y(16.1)), (-4.2, y(10.4)), (-4.2, y(4.0)), (-3.8, y(4.0))]
fpc = poly(fpc_pts, 0.0, 0.10)
for dd in (23.0-4.5, 23.0-7.2):                                   # 2 x dia 0.8 holes
    fpc = fpc.cut(Part.makeCylinder(0.4, 1, V(0, y(dd), -0.5)))
for sx in (-2.25, 2.25):                                          # edge notches
    fpc = fpc.cut(Part.makeCylinder(0.3, 1, V(sx, y(22.0), -0.5)))
bond = box(-3.8, 3.8, bot-0.1, bot+1.6, 1.05, 1.15)
drop = box(-3.8, 3.8, bot-0.1, bot, 0.0, 1.15)
parts["FPC"] = fpc.fuse([bond, drop]).removeSplitter()
stiff = box(-2.25, 2.25, y(23.0), y(19.5), -0.20, 0.0)
for sx in (-2.25, 2.25):
    stiff = stiff.cut(Part.makeCylinder(0.3, 1, V(sx, y(22.0), -0.5)))
parts["FPC_Stiffener"] = stiff
fingers = [box(-1.75+i*0.5-0.15, -1.75+i*0.5+0.15, y(23.0), y(20.4), 0.10, 0.11) for i in range(8)]
parts["Contacts"] = Part.makeCompound(fingers)
objs = []
for name, shp in parts.items():
    o = d.addObject("Part::Feature", name); o.Shape = shp; objs.append(o)
    b = shp.BoundBox
    print("%-16s valid=%s vol=%.3f  X %.2f..%.2f Y %.2f..%.2f Z %.2f..%.2f" % (name, shp.isValid(), shp.Volume, b.XMin, b.XMax, b.YMin, b.YMax, b.ZMin, b.ZMax))
d.recompute()
Import.export(objs, OUT)
