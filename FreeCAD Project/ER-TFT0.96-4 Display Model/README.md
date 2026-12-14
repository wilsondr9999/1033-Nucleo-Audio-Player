# ER-TFT0.96-4 display 3D model

Builds `KiCAD Project/Libraries/3D/East Rising ER-TFT0.96-4.step` (East Rising publishes
no 3D model) with FreeCAD 1.1 headless. Dimensions come from the East Rising outline
drawing and datasheet.

## Run (from this folder)

```
"C:/Program Files/FreeCAD 1.1/bin/FreeCADCmd.exe" build_lcd.py      # writes raw.step (no colours)
python -I colorize.py raw.step colored.step                         # adds AP214 surface colours
"C:/Program Files/FreeCAD 1.1/bin/FreeCADCmd.exe" render.py         # optional preview: render.png
```

Then copy `colored.step` to `KiCAD Project/Libraries/3D/East Rising ER-TFT0.96-4.step`.
`raw.step`, `colored.step` and `render.png` are build outputs and don't need to be kept.

## Notes

- Origin: centre of the 13.50 x 27.95 mm backlight outline. Back face at Z = 0, display
  face toward +Z, FPC flat toward -Y, pin 1 at -X.
- Parts: Backlight_Frame, TFT_Glass, CF_Glass, Polarizer, Active_Area, FPC,
  FPC_Stiffener, Contacts (8 at 0.5 mm pitch).
- Estimated, not from the drawing: the split of the 1.50 mm stack into layers, the FPC
  neck and taper positions, the second FPC hole, the edge notches and the stiffener
  length.
- FreeCADCmd has no ViewObject, so it can't write STEP colours itself; `colorize.py`
  adds them to the STEP text afterwards.
- `render.py` uses matplotlib, so the top view is reliable but the iso views can show
  depth-sorting errors. Check the model in the KiCad 3D viewer.
- The model is attached only to the board copy of J2 (offset 0, -37.25, 1.2; rotation
  0, 0, -180). The library Molex footprint stays without it.
