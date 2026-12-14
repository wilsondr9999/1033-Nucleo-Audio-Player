# Add AP214 surface colours to a FreeCAD STEP: one STYLED_ITEM per product's solid(s).
import re, sys
src, dst = sys.argv[1], sys.argv[2]
COL = {"Backlight_Frame": (0.78, 0.78, 0.80), "TFT_Glass": (0.55, 0.65, 0.70), "CF_Glass": (0.55, 0.65, 0.70),
       "Polarizer": (0.12, 0.12, 0.13), "Active_Area": (0.02, 0.02, 0.03), "FPC": (0.85, 0.50, 0.10),
       "FPC_Stiffener": (0.08, 0.08, 0.08), "Contacts": (0.90, 0.75, 0.30)}
t = open(src, encoding="utf-8").read()
ents = {}
for m in re.finditer(r"#(\d+)\s*=\s*(.*?);\s*\n(?=#|ENDSEC)", t, re.S):
    ents[int(m.group(1))] = m.group(2)
nid = max(ents) + 1
prods = {int(k): re.match(r"PRODUCT\('([^']*)'", v).group(1) for k, v in ents.items() if v.startswith("PRODUCT(")}
pids = sorted(prods)
out, done = [], []
for n, pid in enumerate(pids):
    end = pids[n+1] if n+1 < len(pids) else max(ents)+1
    name = prods[pid]
    solids = [k for k in sorted(ents) if pid < k < end and ents[k].startswith(("MANIFOLD_SOLID_BREP", "BREP_WITH_VOIDS"))]
    if not solids: continue
    rep = next(k for k in sorted(ents) if pid < k < end and "REPRESENTATION(" in ents[k].split("(")[0]+"(" and f"#{solids[0]}" in ents[k])
    ctx = int(re.findall(r"#(\d+)", ents[rep])[-1])
    if name not in COL: sys.exit(f"no colour for {name}")
    r, g, b = COL[name]; styled = []
    for s in solids:
        a = nid; nid += 8
        out += [f"#{a} = COLOUR_RGB('',{r},{g},{b});", f"#{a+1} = FILL_AREA_STYLE_COLOUR('',#{a});",
                f"#{a+2} = FILL_AREA_STYLE('',(#{a+1}));", f"#{a+3} = SURFACE_STYLE_FILL_AREA(#{a+2});",
                f"#{a+4} = SURFACE_SIDE_STYLE('',(#{a+3}));", f"#{a+5} = SURFACE_STYLE_USAGE(.BOTH.,#{a+4});",
                f"#{a+6} = PRESENTATION_STYLE_ASSIGNMENT((#{a+5}));", f"#{a+7} = STYLED_ITEM('color',(#{a+6}),#{s});"]
        styled.append(f"#{a+7}")
    out.append(f"#{nid} = MECHANICAL_DESIGN_GEOMETRIC_PRESENTATION_REPRESENTATION('',({','.join(styled)}),#{ctx});"); nid += 1
    done.append((name, len(solids)))
i = t.index("ENDSEC;", t.index("DATA;"))
t = t[:i] + "\n".join(out) + "\n" + t[i:]
open(dst, "w", encoding="utf-8", newline="\n").write(t)
print(done)
