# OshPark 4-Layer Specs — reference for the 1033 KiCad board setup

Collected 2026-12-12 from:
- https://docs.oshpark.com/design-tools/kicad/
- https://docs.oshpark.com/design-tools/kicad/kicad-design-rules/
- https://docs.oshpark.com/design-tools/kicad/generating-kicad-gerbers/
- https://docs.oshpark.com/services/
- https://docs.oshpark.com/services/four-layer/
- https://docs.oshpark.com/submitting-orders/drill-specs/
- https://docs.oshpark.com/submitting-orders/slots/

OshPark processes uploads with KiCad 9.x; their docs are "valid for KiCad 7 and above" (KiCad 10 not mentioned).

## Stackup (4-layer prototype service)
1.6 mm (63 mil) nominal, Isola FR408-HR (Tg ≥ 175, Dk 3.61 @ 1 GHz), 1 oz outer / 0.5 oz inner copper.
OshPark ignores the stackup entered in KiCad and always builds this one; KiCad's stackup is only for impedance calculations.

| Layer | Thickness |
|---|---|
| Silkscreen | 0.0152 mm (0.6 mil) |
| Solder resist | 0.0152 mm (0.6 mil) |
| F.Cu — 1 oz clad + plated | 0.0432 mm (1.7 mil) |
| Prepreg FR408HR 2113, Dk 3.61 | 0.1999 mm (7.87 mil) |
| In1.Cu — 0.5 oz | 0.0175 mm (0.68 mil) |
| Core FR408HR | 0.9906 mm (39 mil) |
| In2.Cu — 0.5 oz | 0.0175 mm (0.68 mil) |
| Prepreg FR408HR 2113, Dk 3.61 | 0.1999 mm (7.87 mil) |
| B.Cu — 1 oz clad + plated | 0.0432 mm (1.7 mil) |
| Solder resist | 0.0152 mm (0.6 mil) |
| Silkscreen | 0.0152 mm (0.6 mil) |

## Fabrication minimums (4-layer)
| Rule | OshPark minimum | Notes |
|---|---|---|
| Track width | 0.127 mm (5 mil) | |
| Clearance | 0.127 mm (5 mil) | |
| Minimum connection width | 0.127 mm (5 mil) | |
| Annular ring | 0.1016 mm (4 mil) | |
| Via diameter | 0.4572 mm (18 mil) | |
| Through-hole drill | 0.254 mm (10 mil) | Smaller holes are rounded up |
| Copper to hole | 0.127 mm (5 mil) | Plated drill to **inner-layer** copper: 0.254 mm (10 mil) |
| Hole to hole | 0.127 mm (5 mil) | |
| Copper to board edge | 0.381 mm (15 mil) | |
| Silkscreen line / text thickness | 0.127 mm (5 mil) | 0.0762 mm (3 mil) allowed for short lines and text |
| Silkscreen text height, silk-to-pad clearance | user preference | |
| Solder mask expansion | 0.0508 mm (2 mil) | Do not increase; web width 0 |
| Solder mask minimum web | 0.1016 mm (4 mil) | Mask alignment ±0.0762 mm (3 mil) |
| Minimum slot width | 0.508 mm (20 mil) | Plated slots need annular ring; NPTH slots must not cut copper |
| Max drill | 6.35–6.6 mm | Larger holes are milled |
| Outline router / internal cutout router | 1.72 mm / 1.01 mm | Inside corners take these radii |
| Drill tolerance | ±0.0635 mm max (±0.0254 typical) | |

Not supported: blind or buried vias, filled/plated via-in-pad. Castellations allowed but not guaranteed.
Via tenting supported (fill not guaranteed); OshPark recommends tenting.

## Finish and service
ENIG, purple solder mask both sides (SMOBC), high-res DLP silkscreen both sides.
Board size 6.35 mm × 6.35 mm minimum, 406.4 mm × 558.8 mm maximum.
$10 per sq in for three boards; 9–14 calendar days.

## Ordering files
- **Upload Gerbers, not the `.kicad_pcb`.** OshPark accepts a `.kicad_pcb` upload but processes it with KiCad 9.x; this project is made in KiCad 10, which OshPark may not process correctly (decided 2026-12-13).
- For Gerbers, plot F.Cu, In1.Cu, In2.Cu, B.Cu, F/B.SilkScreen, F/B.Mask and Edge.Cuts (paste optional), with X2 format on, aperture macros enabled and "plot on all layers" off.
- For drill files, use Excellon with Absolute origin, Mirror Y off, Alternate drill mode on and decimal format.
